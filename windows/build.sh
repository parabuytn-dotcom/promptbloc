set -e
x86_64-w64-mingw32-windres -c 65001 app.rc -O coff -o app.res
x86_64-w64-mingw32-g++ -std=c++17 -Os -s -municode -mwindows -static -fno-exceptions -fno-rtti -Wall -Wno-enum-compare $EXTRA app.cpp app.res -o ${OUT:-PromptBloc.exe} -lgdiplus -lwinhttp -lcrypt32 -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32 -ldwmapi -luxtheme
