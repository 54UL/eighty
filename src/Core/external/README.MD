# EXTERNAL REPOS FOLDER

clone the next repos into external folder:

```bash
## imgui (docking branch)
git clone -b docking https://github.com/ocornut/imgui.git

## portable file dialogs
git clone https://github.com/samhocevar/portable-file-dialogs.git

## vosk speech recognition (win64 pre-built)
curl -L -o vosk-win64-0.3.45.zip https://github.com/alphacep/vosk-api/releases/download/v0.3.45/vosk-win64-0.3.45.zip
unzip vosk-win64-0.3.45.zip
mv vosk-win64-0.3.45 vosk
rm vosk-win64-0.3.45.zip
```