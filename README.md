# Amp Match – amp-simulator med tonmatchning

En amp-simulator (VST3/AU plus ett fristående program) som får din gitarr att låta som de ljudfiler du ger den.

1. **Lägg till referensfiler.** Dra in WAV-, AIFF-, FLAC- eller MP3-filer med tonen du vill ha. Flera filer går bra, och de vägs ihop till en gemensam målkurva.
2. **Spela in din gitarr.** Tryck *Spela in min gitarr* och spela 15–30 sekunder. Pluginet spelar in den torra signalen.
3. **Tryck *Matcha!*** Pluginet kör din inspelning genom alla tre förstärkarna på nio gainnivåer. Det väljer den kombination vars distortionskaraktär liknar referensen mest. Sedan räknar det fram en **match-EQ** med 100 band (1/12 oktav, 40 Hz–12 kHz) som formar frekvenskurvan efter referensen.

Efteråt kan du skruva på alla rattar som vanligt. *Match-mängd* bestämmer hur mycket av EQ:n som används: 0 % stänger av den och 100 % ger full matchning. Matchningen sparas i ditt projekt.

## Förstärkaren
- **Clean / Crunch / Lead:** ett, två eller tre rörsteg, 4x översamplade så att distortionen inte låter digital.
- **Gain, Bas, Mellan, Diskant, Presence, Master:** vanliga amp-rattar. Master styr hur mycket slutsteget mättas.
- **Gate:** brusspärr.
- **Kabinett:** inbyggd 4x12-simulering. Stäng av den om du kör en egen IR efter pluginet.
- Ingen latens (match-EQ:n är minimum-fas), och den tar några procent CPU.

## Tips för bra matchning
- **Bäst resultat** får du med referenser där gitarren hörs **ensam**, till exempel en isolerad gitarrstem, ett intro eller en egen inspelning. I en färdig låt hörs också bas, trummor och sång, och då blir EQ:n missvisande. Sänk i så fall *Match-mängd* till 50–70 %.
- **Spela ungefär samma sak som i referensen** när du spelar in, alltså ackord om referensen har ackord och melodier om den har melodier. Gainvalet bygger på hur "fuzzig" tonen är, och det påverkas lite av vad du spelar.
- Tycker du att gainvalet blev fel kan du stänga av *Matcha även amp/gain*. Ställ då in amp och gain själv och tryck *Matcha!* igen, så matchas bara EQ:n.
- Matchningen gäller för den samplerate du spelade in med. Byter du samplerate behöver du spela in igen.

---

## Så får du fram pluginfilen
Samma sätt som för Guitar Synth.

**A) GitHub bygger åt dig:** ladda upp mappen, inklusive `.github`, till ett GitHub-repository. Under fliken *Actions* kan du sedan efter ungefär 15 minuter ladda ner *AmpMatch-Windows* eller *AmpMatch-macOS*.

**B) Bygg själv** (Visual Studio 2022 eller Xcode, plus CMake och Git):
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
Filerna hamnar i `build/AmpMatch_artefacts/Release/`.

**Installera:**
- **Windows:** `Amp Match.vst3` till `C:\Program Files\Common Files\VST3\`
- **Mac:** `Amp Match.vst3` till `~/Library/Audio/Plug-Ins/VST3/` och `Amp Match.component` till `~/Library/Audio/Plug-Ins/Components/`

## Projektstruktur
```
Source/DSP/AmpSim.h      förstärkaren (översampling, rörsteg, tonestack, slutsteg, kabinett)
Source/DSP/ToneMatch.h   analys, gain-sökning, minimum-fas match-EQ
Source/Plugin*.cpp/h     JUCE-plugin + gränssnitt (drag & drop, inspelning, kurvvisning)
tests/match_test.cpp     test: en "hemlig rigg" ska matchas från ett annat riff
```
Testet kan köras utan JUCE: `g++ -O2 -std=c++17 -ISource tests/match_test.cpp -o match_test && ./match_test`

Licens: JUCE 8 används under AGPLv3, eller under JUCE:s kommersiella licens.
