# SEAT TOLEDO II – FREE RIDE (v1.3)

Gra samochodowa 3D na PSP: swobodna jazda, drift, tuning, garaż, 4 samochody.
Cały kod jest w C (PSPSDK / PSP GU). Modele i tekstury są generowane w kodzie. Od v1.3 dźwięk korzysta
z plików w folderze `audio/` (muzyka, próbki silnika V8, pisk opon). **Bez tego folderu gra działa jak dawniej**
(dźwięk syntezowany w kodzie) – nic się nie psuje.

## Jak zdobyć gotowy EBOOT.PBP (bez instalowania czegokolwiek)

1. Załóż darmowe konto na github.com i utwórz nowe repozytorium (New repository).
2. Wgraj do niego całą zawartość tego folderu (Add file -> Upload files; przeciągnij pliki
   razem z folderami `src`, `.github`, `tools`, `tests`, oraz `Makefile` i `ICON0.PNG`).
3. Wejdź w zakładkę **Actions**. Uruchomi się zadanie „Zbuduj EBOOT dla PSP”
   (jeśli nie – wybierz je i kliknij *Run workflow*).
4. Po ok. 2-3 minutach otwórz zakończone zadanie i na dole pobierz artefakt **SEATFREERIDE**.
5. Rozpakuj. Dostajesz folder `SEATFREERIDE` z plikiem `EBOOT.PBP`.
   - **Dźwięk (v1.3):** skopiuj folder `audio` (z `SEATFREERIDE_audio_v1_3.zip`) do folderu gry, obok `EBOOT.PBP`,
     czyli `ms0:/PSP/GAME/SEATFREERIDE/audio/` (ok. 33 MB). Folder `audio` nie musi trafiać na GitHub – kopiujesz go ręcznie.
   - PSP: skopiuj folder do `ms0:/PSP/GAME/`.
   - PPSSPP: Gra -> Wczytaj... -> wskaż `EBOOT.PBP`.

Alternatywa na własnym komputerze z Dockerem:
`docker run --rm -v "$PWD":/src -w /src pspdev/pspdev make`

Zapis gry (`save.dat`) trafia do folderu gry obok `EBOOT.PBP`.

## Sterowanie

| Przycisk | Funkcja |
|---|---|
| Analog / D-pad L-P | Skręcanie |
| X | Gaz |
| O | Hamulec (w automacie na postoju: cofanie) |
| Kwadrat | Sprzęgło (także „kop sprzęgłem” do wejścia w drift) |
| Trójkąt | Hamulec ręczny |
| L / R | Bieg w dół / w górę (w automacie L przy postoju: wsteczny/jazda) |
| D-pad Góra | Klakson |
| D-pad Dół (przytrzymaj) | Ustaw auto na kołach |
| SELECT (krótko) | Zmiana kamery (za autem, daleko, maska, z góry, filmowa) |
| SELECT (przytrzymaj 0,5 s) | **Radio: następny utwór** (z dźwiękiem strojenia; przy utworach syntezowanych – następna stacja) |
| START | Pauza (reflektory, pora dnia, pogoda, radio, reset, zakończ jazdę) |

## Co jest w grze

- **Model jazdy**: silnik z krzywą momentu, sprzęgło, 4-6 biegów, przeniesienie masy, koło tarcia
  (gaz/hamowanie kosztuje boczną przyczepność), poślizg kół napędowych, hamulec ręczny,
  przegrzewanie silnika, zgaszenie silnika (tryb pełny manual), ogranicznik obrotów, nawierzchnie
  (asfalt, żwir, kałuże, trawa) i deszcz. 3 tryby skrzyni: Automat / Manual z auto-sprzęgłem / Manual ze sprzęgłem.
  Pomoc w kontrze: brak / lekka / mocna.
- **Drift**: punkty za kąt, prędkość i czas; mnożnik do x10; combo z okresem łaski; bonusy
  *Przejście, Duży kąt, Długi drift, Maraton, Idealna linia, Tuż obok, Stożki*; strefy driftu (x2).
  Uderzenie przerywa combo. Punkty zamieniają się w Credits po zbankowaniu.
- **4 samochody**: SEAT Toledo II (start, FWD), Peugeot 206 (FWD), Fiat 126p (RWD, silnik z tyłu),
  BMW E36 325i (RWD). Każdy ma własny model 3D, silnik (inny dźwięk), masę i prowadzenie.
- **Uszkodzenia**: nadwozie, silnik, skrzynia, zawieszenie, hamulce. Karoseria wgniata się
  w miejscu uderzenia. Silnik słabnie, zawieszenie ściąga, hamulce tracą moc. Naprawa w garażu.
- **Tuning mechaniczny** (8 kategorii, 3 poziomy) i **wizualny** (lakier x14, 4 style felg x 6 kolorów,
  spoilery, obniżenie, pasy, neon, lip, ciemne szyby) z podglądem na żywo w garażu.
- **Mapa przemysłowa** 340x260 m: hale, labirynt kontenerów, silosy, komin, szykana z barier,
  żwirowisko, kałuże, tory ze stożkami (przewracają się), okręgi driftu, latarnie.
- **Dzień / Zachód / Noc**, reflektory, deszcz, dym spod kół, ślady opon, iskry, para z maski,
  pop z wydechu, drżenie kamery, szerszy kąt widzenia przy prędkości, minimapa.
- **Dźwięk (v1.3)** – patrz sekcja „Dźwięk” niżej.
- **14 osiągnięć**, statystyki, automatyczny zapis (checksum chroni przed uszkodzonym plikiem).

## Struktura kodu

`src/physics.c` model jazdy, `src/drift.c` punktacja i osiągnięcia, `src/world.c` mapa i kolizje,
`src/model.c` modele 3D, `src/render.c` renderer GU i HUD, `src/audio.c` miksér, silnik, efekty i syntezator zapasowy,
`src/stream.c` strumieniowanie muzyki (dekoder IMA ADPCM + wątek wczytujący),
`src/game.c` menu i pętla gry, `src/cars.c` dane samochodów i cennik.
Wszystkie parametry samochodów (masa, moc, przełożenia, przyczepność) są w `src/cars.c`.

## Testy (na komputerze, bez PSP)

`tests/` zawiera testy fizyki, driftu/zapisu, audio (silnik, strumieniowanie, perspektywa, DSP głośników), migracji zapisu
i „dymny” test całej gry (losowe wciskanie przycisków i miks audio pod AddressSanitizer). Wszystkie przechodzą.
Przykład: `gcc -O2 -std=gnu99 -fsanitize=address,undefined tests/test_audio.c src/audio.c src/stream.c -lm && ./a.out`
(z korzenia projektu, żeby test widział folder `audio/`).

## Zmiany w v1.1

- Seat Toledo II: nowa bryła (wypukłe pokrywy i boki), prawdziwe nadkola z kołami widocznymi w studniach,
  klinowe reflektory z migaczami, grill z emblematem, zderzaki z wlotami i halogenami, lampy tylne
  zachodzące na boki, czarny słupek B, listwy boczne, wycieraczki, antena, dopracowane wnętrze.
- Koła: gładsza opona z bokami, tarcza hamulcowa widoczna za felgą.
- Wydajność: mapa dzielona na fragmenty z odrzucaniem niewidocznych (frustum culling), ślady opon
  rysowane bezpośrednio, prekalkulowane dane przeszkód w kolizjach.
- Poprawka: poprawny domyślny kolor aut (Peugeot, BMW).

## Dźwięk (v1.3)

**Folder `audio/`** (obok `EBOOT.PBP`):

| Plik | Co to |
|---|---|
| `music01.sfr` … `music05.sfr` | Utwory playlisty (IMA ADPCM stereo 44,1 kHz, wyrównana głośność), strumieniowane z karty pamięci |
| `playlist.txt` | Lista `plik|tytuł`, jeden utwór na linię (do 16) |
| `bank.sfb` | Próbki: silnik V8 (bieg jałowy + 6 warstw obrotów), strzały z wydechu, pętla pisku opon |

Nic z tego nie jest wpisane na sztywno: dodasz własny utwór, uruchamiając
`python3 tools/build_music.py <folder_z_muzyką> audio/` (ffmpeg wymagany) – skrypt zrobi pliki `.sfr` i `playlist.txt`.
Bank próbek buduje `python3 tools/build_bank.py <nagranie_v8> <nagranie_pisku> audio/` (ffmpeg, numpy, scipy).

**Muzyka**: playlista w losowej kolejności (bez powtórzenia utworu z rzędu), crossfade 3,5 s między utworami,
efekt głośników samochodu (obcięty podbas, kopnięcie basu, wycięty środek, przycięta góra, delikatne nasycenie,
wąska scena i odbicia kabiny; włącza się tylko w jeździe), przytłumienie przy kamerach spoza auta i w pauzie.
W Ustawieniach „Muzyka” wybierasz: Wyłączona / **Playlista (losowo)**. (Od v1.4 nie ma już żadnej muzyki syntezowanej.)

**Silnik**: nagranie V8 pocięte na warstwy obrotów i płynnie przechodzące w siebie, wysokość zależy od RPM,
barwa i głośność od obciążenia; na biegu jałowym osobna pętla; zmiana biegu (przerwa momentu), ogranicznik obrotów,
strzały z wydechu z prawdziwego nagrania, wybieg po zgaszeniu silnika (spadek obrotów i wyciszenie).
Każdy samochód ma własny charakter: wysokość próbki, udział syntezatora (rytm własnych cylindrów) i głośność.
Syntezator silnika działa wyłącznie jako zapas, gdy brakuje folderu `audio/`.

**Efekty**: pisk opon z nagrania (głośność i wysokość zależne od poślizgu i prędkości), pisk hamulców przy blokowaniu kół,
szum toczenia zależny od nawierzchni (asfalt, żwir z chrzęstem, kałuża z sykiem, trawa), wiatr z gwizdem przy dużej
prędkości, uderzenia zawieszenia i drżenie nadwozia po zderzeniu, zapadka hamulca ręcznego i stuk przy zwolnieniu,
kliknięcia przełączników (reflektory), strojenie radia przy zmianie utworu.

**Otoczenie**: tło zależne od pory dnia (ptaki w dzień, świerszcze nocą), deszcz w stereo, szum maszyn w pobliżu hal
i komina, brzęczenie lamp nocą; pozycja liczona względem kamery.

**Miks**: osobne głośności – muzyka, silnik, efekty auta (Ustawienia), otoczenie, interfejs (Ustawienia -> Dźwięk).
Stereo i odległość liczone od kamery, ogranicznik chroni przed przesterowaniem.
Zapis gry z v1.2 wczytuje się bez strat (ustawienia audio dostają wartości domyślne).

**Demo do odsłuchu na komputerze**: `demo/demo_przejazd.wav` i `demo/demo_cztery_auta.wav` (renderowane tym samym silnikiem audio;
`tools/render_demo.c`).

**Ograniczenia**: bez folderu `audio/` gra używa dawnego syntezatora. Żaden z samochodów nie ma turbo, więc nie ma efektów turbo.
Silnik V8 powstał z jednego nagrania (bieg jałowy do ok. 4000 obr/min), wyższe obroty to próbki podniesione w górę
z domieszką syntezatora – lepsze wyniki da nagranie z szerszym zakresem obrotów (wystarczy je podmienić w `tools/build_bank.py`).

## Dźwięk – zmiany w v1.4

**Z Twoich nagrań:** klakson (atak + pętla na czas trzymania + wybrzmienie), silnik Porsche 911 (warstwy wysokich obrotów
od ok. 4500 do limitera, miksowane z V8 od niskich obrotów; bez nakładki syntezatora, z nasyceniem i „bite” rosnącym z obrotami
i obciążeniem), stuknięcia skrzyni (wycięte z nagrania Porsche, część impulsowa), tło miasta (6 klipów, losowa kolejność,
crossfade 4,5 s, głośność zależna od pory dnia, deszczu i kamery), muzyka (playlista 8 utworów).

**Usunięte:** wszystkie utwory syntezowane (Midnight Yard, Rust Belt, Sunset Drift, motyw menu), syntezowane ptaki i świerszcze,
syntezowana nakładka silnika, syntezowany klakson (zostaje tylko jako zapas bez pliku).

**Nowe zachowanie:**
- zmiana biegu: stuk gra w chwili faktycznego wejścia biegu (koniec przerwy w momencie), nie na jej początku;
- hamulce: cichy stuk tłoczka przy mocnym nacisku (>55 % pedału, prędkość > 2,5 m/s, nie częściej niż co ~0,5 s) i „psss” przy zwolnieniu po dłuższym hamowaniu;
- uszkodzenia (zdrowie części z gry): silnik – tykanie zsynchronizowane z obrotami; skrzynia – wycie rosnące z prędkością; zawieszenie – stuki i skrzypienie
  przy wybojach; nadwozie – grzechot; hamulce – pisk i zgrzyt. Przy ~90–100 % zdrowia nic nie słychać, im gorzej, tym głośniej i gęściej;
- piasek: ciemne, ziarniste szuranie; trawa: miękkie szuranie; oba bez wysokich tonów, głośność rośnie z prędkością;
- radio: krótki, cichy szum tylko przy przełączeniu utworu (SELECT), jeszcze cichszy przy samoczynnej zmianie utworu.

### Własne dźwięki (bez zmian w kodzie)
`python3 tools/build_assets.py --out audio/ --rain deszcz.wav --sfx brkon=hamulec.wav --sfx static=radio.wav ...`
Deszcz (`rain.sfr`), hamulce (`brkon`/`brkoff`), szum radia (`static`), uszkodzenia (`dtick`, `drattle`, `dsqueak`, `dclank`, `dcreak`)
i stuk skrzyni (`shift`) – gdy plik jest, zastępuje wersję syntezowaną. Dopóki nie ma `rain.sfr`, deszcz gra z dawnego syntezatora.
