# CYD FM TX SI4713 V7 — szybki start

Pełna instrukcja: [PDF](CYD_FM_TX_V7_Dokumentacja_PL.pdf). [Schemat połączeń](wiring.svg).

1. Wyłącz zasilanie. Podłącz SDA/SDIO do GPIO19, SCL/SCLK do GPIO18, RST do GPIO23 i wspólną masę. Zasilanie SI4713 według dokumentacji konkretnego modułu. Nie używaj karty SD.
2. Sygnał audio podłącz do LIN/RIN; GPIO35 jest oddzielnym wejściem pomiarowym waterfall. Sprawdź polaryzację i zakres napięcia ADC. Mikrofon elektretowy może wymagać zasilania i przedwzmacniacza.
3. Otwórz katalog projektu w PlatformIO. Uruchom `pio run -e cyd`, następnie `pio run -e cyd -t upload --upload-port COM3`. Monitor: `pio device monitor -p COM3 -b 115200`.
4. **Nadajnik uruchamia RF automatycznie przy każdym starcie.** Testuj w odpowiednio ekranowanym lub dopasowanym stanowisku pomiarowym. TX OFF / `!off` wyłącza RF tylko do następnego restartu.
5. W razie potrzeby wykonaj kalibrację dotyku (5 punktów), ustaw częstotliwość i moc. SETTINGS wybiera LINE/MIC/MIC MAX. `!audio` pokazuje odczyt parametrów audio.
6. EDIT RDS: PS (8 znaków), RadioText (64 znaki), SAVE. Na liście jedno dotknięcie zaznacza, dwa wczytują; ADD zapisuje lub nadpisuje. FFT/WF wyświetla widmo mikrofonu GPIO35.

Zakaz sprzedaży i komercyjnego użycia materiałów projektu: [LICENSE](../LICENSE). Kod udostępniony na licencji niekomercyjnej, nie formalne open source. Zależności zewnętrzne mają własne licencje. Kompilacja V7 i sprzęt nie zostały niezależnie zweryfikowane.
