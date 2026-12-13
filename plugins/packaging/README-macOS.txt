SouqSound Plugins - macOS 11+ (Intel et Apple Silicon, VST3 et AU)

1. Copie les fichiers .vst3 dans       ~/Library/Audio/Plug-Ins/VST3
   et les fichiers .component dans    ~/Library/Audio/Plug-Ins/Components
   (Finder : Aller > Aller au dossier, colle le chemin).
2. Cette version n'est pas encore signée par Apple. Ouvre Terminal et lance une fois :
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/SouqSound* ~/Library/Audio/Plug-Ins/Components/SouqSound*
3. Ouvre ton DAW et relance la recherche de plugins (Logic : redémarre-le).

---
1. Copy the .vst3 files to ~/Library/Audio/Plug-Ins/VST3 and the .component files
   to ~/Library/Audio/Plug-Ins/Components.
2. Not yet signed by Apple: run the xattr command above once in Terminal.
3. Rescan the plugins in your DAW.
