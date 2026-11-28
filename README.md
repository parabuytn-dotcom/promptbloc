# PromptBloc

Bloc-notes de projets pour Claude Code : prompts classés par priorité (avec fichiers joints), fonctionnalités, points forts, points à corriger sur une seule page, photos, rappels et notes.

Outils : PDF à partir d'images, compression de PDF, transcription d'images avec l'API Gemini (clé personnelle, stockée chiffrée sur l'appareil).

- `ios/` : application iPhone (SwiftUI, iOS 16+). GitHub Actions produit `PromptBloc.ipa` (non signé, à installer avec iLoader).
- `windows/` : application Windows (C++/Win32). Compilation avec MinGW-w64 : `bash build.sh`.
- `supabase/` : description de la base de synchronisation.

La clé présente dans le code est la clé *publique* Supabase. L'accès aux données exige un compte autorisé.
