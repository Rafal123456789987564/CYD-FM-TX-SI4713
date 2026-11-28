# Publikacja na GitHub

Pakiet jest przygotowany do założenia repozytorium. Przed publikacją zweryfikuj, czy masz prawa do licencjonowania wszystkich oryginalnych plików; pozostaw licencje zewnętrzne i zachowaj wymagane informacje o autorstwie. Własny tekst LICENSE wymaga akceptacji właściciela praw; nie wybieraj MIT ani GPL w kreatorze GitHub (nie zapewniają zakazu sprzedaży).

## Przez przeglądarkę

1. Rozpakuj ZIP. Otwórz https://github.com/new i utwórz repozytorium `CYD-FM-TX-SI4713`.
2. Na początek wybierz Private, aby sprawdzić zawartość. Nie dodawaj automatycznie README ani licencji.
3. Wgraj pliki i katalogi z wnętrza rozpakowanego folderu, nie sam plik ZIP. Można użyć GitHub Desktop albo Git CLI (poniżej).
4. Zweryfikuj README, podgląd PDF i LICENSE. Po sprawdzeniu praw i ostrzeżeń zmień widoczność na Public, jeśli chcesz udostępnić projekt wszystkim.
5. W Releases utwórz tag `v7.0.0` i dołącz PDF; nie publikuj binariów bez sprawdzenia licencji zależności.

## Git CLI (PowerShell, z katalogu repozytorium)

```powershell
git init -b main
git add .
git commit -m "Initial CYD FM TX SI4713 V7 release"
git remote add origin https://github.com/TWOJ_LOGIN/CYD-FM-TX-SI4713.git
git push -u origin main
git tag v7.0.0
git push origin v7.0.0
```

Zastąp TWOJ_LOGIN swoim loginem; adres jest szablonem, nie istniejącym repozytorium. Wymagany Git i uwierzytelnienie GitHub. Nie udostępniaj danych prywatnych z logów. Repozytorium nie zostało opublikowane przez asystenta.
