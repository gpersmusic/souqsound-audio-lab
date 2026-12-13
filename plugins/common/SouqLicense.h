// Plugin licences: sign-in with the Audio Lab account, checked offline.
//
// The plugin asks the site for a code (POST /v1/plugin-auth/start), opens the activation
// page in the browser, and polls until the user has approved it while signed in. It then
// receives a licence, `base64url(json).hex(signature)`, signed with RSA PKCS#1 v1.5 /
// SHA-256 by the server (services/engine/src/souqlab_server/plugin_license.py). The
// public modulus is built in (license_public_key.txt). The licence names this computer
// and, per plugin, "full" or "se"; it is stored once for all SouqSound plugins in the
// user's application data folder and refreshed online once a day when possible.
// Header-only, included by each plugin. Needs juce_cryptography.
#pragma once

#include <atomic>
#include <mutex>

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>

#include "souq_license_config.h"  // generated: kLicenseModulusHex, kSiteUrl

namespace souqlic {

enum class Level { none = 0, se = 1, full = 2 };

// a build without common/license_public_key.txt (local development) checks no licence
inline bool licensingEnabled() { return kLicenseModulusHex[0] != '\0'; }

// ------------------------------------------------------------------ signature
inline juce::MemoryBlock fromHex(const juce::String& hex) {
    juce::MemoryBlock mb;
    mb.loadFromHexString(hex);
    return mb;
}

// RSASSA-PKCS1-v1_5 with SHA-256, e = 65537
inline bool verifySignature(const juce::String& modulusHex, const juce::String& message, const juce::String& sigHex) {
    if (sigHex.isEmpty() || !sigHex.containsOnly("0123456789abcdefABCDEF")) return false;
    juce::BigInteger n, s;
    n.parseString(modulusHex, 16);
    s.parseString(sigHex, 16);
    if (n.isZero() || s.isZero() || s.compareAbsolute(n) >= 0) return false;
    s.exponentModulo(juce::BigInteger(65537), n);

    const int k = (n.getHighestBit() + 8) / 8;
    static const juce::uint8 digestInfo[] = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
                                             0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    const auto hash = juce::SHA256(message.toRawUTF8(), message.getNumBytesAsUTF8()).getRawData();
    const int t = static_cast<int>(sizeof(digestInfo)) + static_cast<int>(hash.getSize());
    if (k < t + 11) return false;
    juce::HeapBlock<juce::uint8> em(static_cast<size_t>(k), true);  // big-endian 00 01 FF..FF 00 T
    em[1] = 0x01;
    for (int i = 2; i < k - t - 1; ++i) em[i] = 0xff;
    memcpy(em + (k - t), digestInfo, sizeof(digestInfo));
    memcpy(em + (k - static_cast<int>(hash.getSize())), hash.getData(), hash.getSize());
    juce::MemoryBlock le(static_cast<size_t>(k));  // BigInteger loads little-endian
    for (int i = 0; i < k; ++i) static_cast<juce::uint8*>(le.getData())[i] = em[k - 1 - i];
    juce::BigInteger expected;
    expected.loadFromMemoryBlock(le);
    return s == expected;
}

inline juce::String base64UrlDecode(juce::String s) {
    s = s.replaceCharacter('-', '+').replaceCharacter('_', '/');
    while (s.length() % 4 != 0) s << "=";
    juce::MemoryOutputStream out;
    if (!juce::Base64::convertFromBase64(out, s)) return {};
    return out.toUTF8();
}

struct Licence {
    bool valid = false;
    juce::String email, machine, plan;
    juce::int64 issued = 0, refreshAfter = 0, expires = 0;
    juce::var entitlements;

    Level levelFor(const juce::String& plugin) const {
        if (!valid) return Level::none;
        const auto v = entitlements.getProperty(plugin, {}).toString();
        return v == "full" ? Level::full : v == "se" ? Level::se : Level::none;
    }
};

// Checks the signature only; the caller checks the computer and the dates.
inline Licence parseLicence(const juce::String& token, const juce::String& modulusHex = kLicenseModulusHex) {
    Licence l;
    const auto body = token.trim().upToFirstOccurrenceOf(".", false, false);
    const auto sig = token.trim().fromFirstOccurrenceOf(".", false, false);
    if (body.isEmpty() || !verifySignature(modulusHex, body, sig)) return l;
    const auto json = juce::JSON::parse(base64UrlDecode(body));
    if (!json.isObject() || static_cast<int>(json.getProperty("v", 0)) != 1) return l;
    l.email = json.getProperty("email", {}).toString();
    l.machine = json.getProperty("mid", {}).toString();
    l.plan = json.getProperty("plan", {}).toString();
    l.issued = static_cast<juce::int64>(json.getProperty("iat", 0));
    l.refreshAfter = static_cast<juce::int64>(json.getProperty("refresh", 0));
    l.expires = static_cast<juce::int64>(json.getProperty("exp", 0));
    l.entitlements = json.getProperty("ent", {});
    l.valid = true;
    return l;
}

// ------------------------------------------------------------------ this computer
inline juce::File folder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("SouqSound");
}

inline juce::String machineId() {
    static const juce::String id = [] {
        auto raw = juce::SystemStats::getUniqueDeviceID();
        if (raw.isEmpty()) raw = juce::SystemStats::getComputerName() + juce::SystemStats::getLogonName();
        return juce::SHA256((raw + "|souqsound-plugins").toUTF8()).toHexString().substring(0, 40);
    }();
    return id;
}

inline juce::String siteUrl() {
    // a file next to the licence can point the plugins at another server (tests, staging)
    const auto f = folder().getChildFile("site.txt");
    const auto s = f.existsAsFile() ? f.loadFileAsString().trim() : juce::String();
    return (s.startsWith("http") ? s : juce::String(kSiteUrl)).trimCharactersAtEnd("/");
}

inline juce::int64 nowSeconds() { return juce::Time::currentTimeMillis() / 1000; }

// ------------------------------------------------------------------ manager
// One per plugin binary (juce::SharedResourcePointer<Manager>). Public methods are called
// on the message thread; network calls run on the manager's own thread, and listeners
// (juce::ChangeListener) hear about every change on the message thread.
class Manager : public juce::ChangeBroadcaster, private juce::Thread {
public:
    enum class State { signedOut, waitingForApproval, signedIn, error };

    Manager() : juce::Thread("SouqSound licence") {
        if (!licensingEnabled()) return;
        load();
        if (current_.valid && nowSeconds() >= current_.refreshAfter) begin(Job::refresh);
    }
    ~Manager() override { stopThread(4000); }

    // the level for one plugin right now; the audio thread reads it through an atomic
    Level level(const juce::String& plugin) const {
        if (!licensingEnabled()) return Level::full;
        std::lock_guard<std::mutex> g(lock_);
        return levelLocked(plugin);
    }
    State state() const { return state_.load(); }
    juce::String email() const { std::lock_guard<std::mutex> g(lock_); return current_.valid ? current_.email : juce::String(); }
    juce::String userCode() const { std::lock_guard<std::mutex> g(lock_); return userCode_; }
    juce::String verificationUrl() const { std::lock_guard<std::mutex> g(lock_); return verifyUrl_; }
    juce::String message() const { std::lock_guard<std::mutex> g(lock_); return message_; }
    bool expired() const { std::lock_guard<std::mutex> g(lock_); return current_.valid && nowSeconds() > current_.expires; }

    void signIn(const juce::String& plugin) {
        if (isThreadRunning()) return;
        plugin_ = plugin;
        begin(Job::signIn);
    }
    void cancel() { signalThreadShouldExit(); }
    void signOut() {
        stopThread(4000);
        licenceFile().deleteFile();
        std::lock_guard<std::mutex> g(lock_);
        current_ = {};
        state_ = State::signedOut;
        message_ = {};
        sendChangeMessage();
    }
    void openActivationPage() const { juce::URL(verificationUrl()).launchInDefaultBrowser(); }

    // A request on behalf of the signed-in account: posts {"license": ...} to `path`.
    // Blocks, so call it from a worker thread. On failure returns void and sets `error`.
    static juce::var callForAccount(const juce::String& path, juce::String& error) {
        const auto token = licenceFile().loadFileAsString().trim();
        if (token.isEmpty()) {
            error = juce::String::fromUTF8("Connecte d'abord le plugin à ton compte.");
            return {};
        }
        auto* o = new juce::DynamicObject();
        o->setProperty("license", token);
        int status = 0;
        const auto r = post(path, juce::var(o), status);
        if (status != 200) {
            error = errorText(r);
            return {};
        }
        return r;
    }

private:
    enum class Job { signIn, refresh };

    static juce::File licenceFile() { return folder().getChildFile("licence.txt"); }

    Level levelLocked(const juce::String& plugin) const {
        if (!current_.valid || current_.machine != machineId() || nowSeconds() > current_.expires) return Level::none;
        return current_.levelFor(plugin);
    }

    void load() {
        const auto l = parseLicence(licenceFile().loadFileAsString());
        std::lock_guard<std::mutex> g(lock_);
        current_ = l.valid && l.machine == machineId() ? l : Licence{};
        state_ = current_.valid ? State::signedIn : State::signedOut;
    }

    bool store(const juce::String& token) {
        const auto l = parseLicence(token);
        if (!l.valid || l.machine != machineId()) return false;
        folder().createDirectory();
        licenceFile().replaceWithText(token);
        std::lock_guard<std::mutex> g(lock_);
        current_ = l;
        state_ = State::signedIn;
        message_ = {};
        return true;
    }

    void begin(Job j) {
        job_ = j;
        startThread();
    }

    void say(State s, const juce::String& msg) {
        {
            std::lock_guard<std::mutex> g(lock_);
            message_ = msg;
        }
        state_ = s;
        sendChangeMessage();
    }

    static juce::var post(const juce::String& path, const juce::var& body, int& status) {
        status = 0;
        const auto url = juce::URL(siteUrl() + path).withPOSTData(juce::JSON::toString(body, true));
        auto opts = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
                        .withExtraHeaders("Content-Type: application/json")
                        .withConnectionTimeoutMs(10000)
                        .withStatusCode(&status);
        auto in = url.createInputStream(opts);
        if (in == nullptr) return {};
        return juce::JSON::parse(in->readEntireStreamAsString());
    }

    static juce::String errorText(const juce::var& r) {
        const auto m = r.getProperty("error", {}).getProperty("message", {}).toString();
        return m.isNotEmpty() ? m : juce::String::fromUTF8("Le serveur ne répond pas. Vérifie ta connexion et réessaie.");
    }

    void run() override {
        if (job_ == Job::refresh) {
            int status = 0;
            const auto token = licenceFile().loadFileAsString().trim();
            auto* o = new juce::DynamicObject();
            o->setProperty("license", token);
            const auto r = post("/v1/plugin-auth/refresh", juce::var(o), status);
            if (status == 200 && store(r.getProperty("license", {}).toString())) {
                sendChangeMessage();
            } else if (status == 401) {
                // removed from the account on the site: forget the licence
                licenceFile().deleteFile();
                {
                    std::lock_guard<std::mutex> g(lock_);
                    current_ = {};
                }
                say(State::signedOut, errorText(r));
            }
            // offline or server error: keep the licence until it expires
            return;
        }

        int status = 0;
        auto* o = new juce::DynamicObject();
        o->setProperty("machine_id", machineId());
        o->setProperty("machine_name", juce::SystemStats::getComputerName().substring(0, 120).trim().isEmpty()
                                           ? juce::String("Ordinateur") : juce::SystemStats::getComputerName().substring(0, 120));
        o->setProperty("plugin", plugin_);
        const auto start = post("/v1/plugin-auth/start", juce::var(o), status);
        if (status != 200) {
            say(State::error, errorText(start));
            return;
        }
        const auto device = start.getProperty("device_code", {}).toString();
        {
            std::lock_guard<std::mutex> g(lock_);
            userCode_ = start.getProperty("user_code", {}).toString();
            verifyUrl_ = start.getProperty("verification_url", {}).toString();
        }
        say(State::waitingForApproval, {});
        juce::URL(verificationUrl()).launchInDefaultBrowser();

        const int interval = juce::jlimit(2, 30, static_cast<int>(start.getProperty("interval", 3)));
        const auto deadline = nowSeconds() + static_cast<int>(start.getProperty("expires_in", 600));
        while (!threadShouldExit() && nowSeconds() < deadline) {
            if (wait(interval * 1000)) break;
            auto* p = new juce::DynamicObject();
            p->setProperty("device_code", device);
            const auto r = post("/v1/plugin-auth/poll", juce::var(p), status);
            const auto st = r.getProperty("status", {}).toString();
            if (status == 200 && st == "approved") {
                if (store(r.getProperty("license", {}).toString())) {
                    sendChangeMessage();
                } else {
                    say(State::error, juce::String::fromUTF8("La licence reçue n'est pas valide pour cet ordinateur."));
                }
                return;
            }
            if (st == "expired" || status == 404) break;
        }
        if (threadShouldExit()) {
            bool had;
            {
                std::lock_guard<std::mutex> g(lock_);
                had = current_.valid;
            }
            say(had ? State::signedIn : State::signedOut, {});
            return;
        }
        say(State::error, juce::String::fromUTF8("Le code a expiré. Clique à nouveau sur « Se connecter »."));
    }

    mutable std::mutex lock_;
    Licence current_;
    std::atomic<State> state_{State::signedOut};
    juce::String userCode_, verifyUrl_, message_, plugin_;
    Job job_ = Job::signIn;
};

// What one plugin may do, for its processor: read on the audio thread (level()),
// kept up to date on the message thread when the licence changes or expires.
class Gate : private juce::ChangeListener, private juce::Timer {
public:
    explicit Gate(juce::String pluginId) : id_(std::move(pluginId)) {
        m_->addChangeListener(this);
        update();
        startTimer(60 * 1000);
    }
    ~Gate() override { m_->removeChangeListener(this); }

    Level level() const noexcept { return static_cast<Level>(level_.load(std::memory_order_relaxed)); }
    bool allowed() const noexcept { return level() != Level::none; }
    Manager& manager() { return *m_; }
    const juce::String& pluginId() const { return id_; }

private:
    void update() { level_ = static_cast<int>(m_->level(id_)); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { update(); }
    void timerCallback() override { update(); }

    juce::SharedResourcePointer<Manager> m_;
    juce::String id_;
    std::atomic<int> level_{0};
};

} // namespace souqlic
