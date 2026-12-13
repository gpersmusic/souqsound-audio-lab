# Signing the Windows installer

Without a signature, Windows SmartScreen shows "Windows protected your PC / unknown
publisher" when the installer is opened. The Plugins workflow signs the plugin binaries
and the installer with **Azure Artifact Signing** (formerly Trusted Signing) as soon as
the repository has the secrets below. Until then those steps are skipped.

## One-time setup (owner)

1. Create an Azure account and a subscription (pay as you go): https://portal.azure.com
2. In the subscription: **Resource providers** > register `Microsoft.CodeSigning`.
3. Create an **Artifact Signing account** (Basic plan), region close to you (e.g. West Europe).
   Note its **endpoint** (e.g. `https://weu.codesigning.azure.net/`) and **name**.
4. Give yourself the role **Artifact Signing Identity Verifier** on that account, then
   create an **identity validation** (Public Trust). In the EU this must be done for an
   organization (company with its registration details); individual developers are only
   accepted in the USA and Canada. Validation takes from a few hours to a few days.
5. Create a **certificate profile** (Public Trust) on that identity. Note its **name**.
6. Microsoft Entra ID > **App registrations** > New registration (e.g. `souqsound-signing`).
   Note the **Directory (tenant) ID** and **Application (client) ID**, then
   **Certificates & secrets** > New client secret: note its **value**.
7. On the signing account: **Access control (IAM)** > add the role
   **Artifact Signing Certificate Profile Signer** to that app registration.
8. GitHub > repository > Settings > Secrets and variables > Actions > New repository secret:

   | Secret | Value |
   |---|---|
   | `AZURE_TENANT_ID` | Directory (tenant) ID |
   | `AZURE_CLIENT_ID` | Application (client) ID |
   | `AZURE_CLIENT_SECRET` | client secret value |
   | `ARTIFACT_SIGNING_ENDPOINT` | endpoint from step 3 |
   | `ARTIFACT_SIGNING_ACCOUNT` | account name from step 3 |
   | `ARTIFACT_SIGNING_PROFILE` | certificate profile name from step 5 |

The next build of `main` is then signed. A new publisher can still see SmartScreen for a
short while until its reputation builds up; the signature is what makes that happen.
