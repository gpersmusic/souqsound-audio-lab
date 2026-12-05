# Mettre Audio Lab en ligne sur un VPS Hostinger

Testé pour un VPS KVM 1 (1 vCPU, 4 Go RAM) sous Ubuntu 22.04 ou 24.04.
Tout tourne sur le VPS : le site, l'API, l'analyse audio, Redis et le HTTPS.
La base de données et les comptes restent sur Supabase.

## 1. Acheter et préparer le VPS
1. hPanel > VPS > choisir **KVM 1**, système **Ubuntu 24.04** (sans panneau de contrôle).
2. Noter l'adresse IP du VPS.
3. (Optionnel) Si tu as un domaine, par exemple `lab.souqsound.com`, crée un enregistrement DNS
   **A** qui pointe vers cette IP. Sans domaine, le script te donne une adresse
   `xx-xx-xx-xx.sslip.io` qui marche tout de suite, avec HTTPS.

## 2. Installer
Dans hPanel > VPS > **Terminal du navigateur**, colle :

```bash
curl -fsSL https://raw.githubusercontent.com/gpersmusic/souqsound-audio-lab/main/scripts/deploy-hostinger.sh | bash
```

Le script demande :
- le domaine (Entrée pour l'adresse sslip.io) ;
- l'hôte du "Session pooler" (Supabase > Connect), Entrée pour la valeur proposée ;
- le mot de passe de la base Supabase (il ne s'affiche pas quand tu le tapes).

Il installe Docker, ajoute 2 Go de swap, construit l'app (5 à 10 minutes la première fois)
et vérifie que l'API répond. Le mot de passe est gardé dans `/opt/souqsound-audio-lab/.env`,
lisible seulement par root, jamais dans GitHub.

## 3. Régler Supabase
Supabase > Authentication > URL Configuration : mettre **Site URL** à l'adresse
affichée à la fin du script (`https://...`).

## Mettre à jour
Relancer la même commande. Le `.env` et les fichiers audio envoyés sont conservés.

## Dépannage
```bash
cd /opt/souqsound-audio-lab
docker compose -f docker-compose.prod.yml ps
docker compose -f docker-compose.prod.yml logs -f api worker
```
