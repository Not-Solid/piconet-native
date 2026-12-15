# Rennstall: ein Team-Manager in Piconet (Konzept)

Status: Konzept, kein Code. Branch `feature/team-manager`, Basis `main` mit Piconet 0.7.60. "Rennstall" ist ein
Arbeitstitel. Rechtliche Aussagen sind eine Einschätzung, keine Rechtsberatung.

## Worum es geht

Ein zweites Spiel im Spiel. Du fährst nicht, du führst einen Rennstall: zwei Maschinen, ein Budget, eine Heimstrecke.
Die Rennen fahren die Computerfahrer des Spiels, du schaust zu und entscheidest davor und danach. Ziel ist der
Aufstieg bis in die höchste Liga. Bezahlt wird alles mit Tickets, derselben Währung, die du auch in Online-Rennen
verdienst und dort auf dich selbst setzen kannst.

## Vorbilder und was daraus übernommen wird

| Spiel | Mechanik dort | Bei uns |
|---|---|---|
| Motorsport Manager | Mehrere Rennserien übereinander, man arbeitet sich hoch; Teile entwickeln; Rennen ansehen | Ligen mit Aufstieg, Entwicklung in wenigen Bereichen, Zuschauer-Rennen |
| iGP Manager | Liga-Stufen Rookie, Pro, Elite mit Level-Deckel 10, 20, 30; wer drüber liegt, bekommt Ballast; Ausbau des Hauptquartiers hängt am Level | Entwicklungsdeckel je Liga, damit niemand eine Liga mit Geld erschlägt |
| Hattrick | Stadion mit Platzarten: Bau kostet einmal, Unterhalt laufend, Einnahmen je Heimspiel; Zuschauer hängen an Tabellenplatz und Stimmung | Heimstrecke mit Tribünen nach genau diesem Muster |
| F-Zero GX | Tickets aus Grand Prix und Story, Shop für Maschinen, Teile und Story-Kapitel; Klassen Novice bis Master | Währung, Preisniveau und Liga-Namen |

Quellen: [Motorsport Manager](https://en.wikipedia.org/wiki/Motorsport_Manager),
[iGP Manager, Hilfe](https://igpmanager.com/account/helpdesk/faq/i/Miscellaneous),
[Hattrick, Stadionregeln](https://www.hattrick.org/en-us/Help/Rules/Stadium.aspx),
[F-Zero Shop](https://mail.mutecity.org/wiki/F-Zero_Shop).

## Spielschleife

1. **Vor dem Rennen:** Entwicklung kaufen, Setup wählen (die Einstellkurve Beschleunigung gegen Höchsttempo gibt es schon),
   Startgebühr zahlen.
2. **Rennen:** 30 Maschinen, deine zwei fahren als Bots. Du schaust zu oder überspringst zum Ergebnis.
3. **Nach dem Rennen:** Preisgeld, Verschleiß, Tabelle. Bei Heimrennen kommen Zuschauereinnahmen dazu.
4. **Saison:** fünf Rennen, wie ein Cup des Spiels. Danach Auf- und Abstieg.

## Ligen

Vier Ligen mit den Klassennamen des Spiels: **Novice, Standard, Expert, Master.** Die Gegner fahren auf der passenden
Könnensstufe der Computerfahrer, davon hat das Spiel genau vier. 15 Teams mit je zwei Maschinen. Die besten drei
Teams steigen auf, die letzten drei ab. Die anderen 14 Teams verwaltet der Computer nach einfachen Regeln.

Jede Liga hat einen Entwicklungsdeckel. Wer absteigt, behält sein Material, wird aber auf den Deckel gedrosselt.

## Rennstall und Entwicklung

Vier Bereiche je Maschine, jeder mit Stufen, jeder wirkt auf Werte, die die Modus-Sprache pro Sitz setzen kann:

| Bereich | Wirkt auf |
|---|---|
| Antrieb | Höchsttempo, Beschleunigung |
| Booster | Stärke und Dauer des Boosts |
| Fahrwerk | Grip, Lenkung |
| Karosserie | Robustheit, Gewicht |

Dazu Verschleiß je Rennen und eine Tagesform je Fahrer als kleiner Zufallsaufschlag. Echte Fahrerpersönlichkeiten
gibt es nicht: die Fahr-KI ist Spielcode mit vier Stufen. Können wird über die Werte der Maschine dargestellt.

Team-Look kommt aus der Garage: Eigenbauten und Embleme sind schon da.

## Heimstrecke und Stadion

Die Heimstrecke ist eine vorhandene Strecke, die du dir aussuchst. Ausgebaut wird in vier Anlagen:

| Anlage | Effekt | Kostenmuster |
|---|---|---|
| Tribünen (Steh, Sitz, Dach, Logen) | Tickets je Heimrennen; Auslastung hängt am Tabellenplatz | Bau einmalig, Unterhalt je Rennen |
| Boxenanlage | Mehr Energie in der Boxenzone bei Heimrennen | Bau, Unterhalt |
| Werkstatt | Entwicklung billiger, weniger Verschleiß | Bau |
| Windkanal | Hebt den Entwicklungsdeckel leicht an | Bau, nur ab Expert |

Das Stadion lebt zuerst nur im Menü. Sichtbare Tribünen an der Strecke wären neue Streckendaten: offline als Mod
denkbar, online lässt der Schutz das nicht zu. Das ist ein späteres, eigenes Vorhaben.

## Währung: Tickets

Die Währung der Story ist **Tickets**. Einen Kontostand in Credits kennt der Spielstand nicht. Tickets verdient man im
Original in Grand Prix und Story und gibt sie im Shop aus, auch für die Story-Kapitel.

Vorschlag: **ein einziger Kontostand**, nämlich der Ticketstand im Spielstand des Spiels, den der Shop der Garage schon
liest und belastet (`menu/menu_progress.h`, höchstens 99999).

| Tickets verdienen | Tickets ausgeben |
|---|---|
| Online-Rennen, nach Platz und Feldgröße | Manager: Entwicklung, Stadion, Startgebühren |
| Manager: Preisgeld, Zuschauer | Garage-Shop: Maschinen, Teile (gibt es schon) |
| Gewonnene Tipps | Tipp-Einsätze |

Preisanker aus dem Original: Maschinen 7 bis 20 Tickets, Story-Kapitel 20 bis 60, ein Cup-Sieg 15 (Novice) bis 55
(Master). Der Manager rechnet in derselben Größenordnung.

## Verdienst nach Online-Rennen

Gezählt werden nur menschliche Fahrer. `N` ist ihre Zahl am Start, `Platz` der Rang unter ihnen.

    Tickets = 12 × (N − Platz)² / (29 × (N − 1)), gerundet; ein Sieg bringt mindestens 1

| Feld | Sieg | Platz 2 | Platz 3 | Mitte | Letzter |
|---|---|---|---|---|---|
| 2 Fahrer | 1 | 0 | | | 0 |
| 8 Fahrer | 3 | 2 | 1 | 1 | 0 |
| 16 Fahrer | 6 | 5 | 5 | 2 | 0 |
| 30 Fahrer | 12 | 11 | 10 | 3 | 0 |

Ein Sieg gegen 29 Menschen ist damit zwölfmal so viel wert wie ein Sieg im Duell, und er liegt bei dem, was das
Original für ein Master-Rennen zahlt (55 Tickets für fünf Rennen). Wer aufgibt, bekommt nichts.

## Tipps in Online-Rennen

Vor dem Start, im Fenster der Maschinenwahl, eine Karte: **Sieg, Podium oder obere Hälfte**, Einsatz 1 bis 10 Tickets.
Die Quote ist die faire Quote bei gleich starken Fahrern: Feldgröße geteilt durch die Zahl der gedeckten Plätze. Bei
16 Fahrern zahlt "Sieg" also 16-fach, "Podium" gut 5-fach.

Getippt wird in der ersten Fassung nur auf sich selbst. Wer auf andere tippt und selbst mitfährt, hat einen Grund zu
verlieren. Tipps als Zuschauer sind die zweite Ausbaustufe.

## Was nur lokal geht

Der Kontostand liegt in einer Datei auf deinem Rechner. Das heißt:

- Er ist nicht fälschungssicher. Wer die Datei ändert, ist reich. Ohne Rangliste und ohne Handel schadet das niemandem.
- Andere sehen deine Tipps nicht. Es gibt keinen gemeinsamen Topf, die Bank ist dein eigenes Programm.
- Eine Liga gegen echte andere Manager gibt es nicht.

Alles davon bräuchte Guthaben und Wetten auf dem Server, also Änderungen an Protokoll und Dienst. Beide gehören
Upstream und werden vom Fork nicht angefasst.

## Leitplanken

- Tickets werden nur erspielt. Kein Kauf, keine Auszahlung, keine Übertragung zwischen Spielern, keine Sachpreise. Ohne
  Entgelt ist ein Tipp kein Glücksspiel im Sinn von § 3 GlüStV.
- "Tipp" und "Prognose" statt Casino-Sprache, und es bleibt Nebensache.
- Kein Markenname im Titel, eigene Teams statt Figuren des Originals als Angestellte.

## Reihenfolge, falls gebaut wird

1. **Beweisrennen:** eine Modusdatei, zwei Sitze mit eigenen Werten, alle als Bots. Messen, ob Ergebnisse streuen. Das
   entscheidet, ob der Manager Spaß machen kann.
2. **Tickets nach Online-Rennen:** klein, für sich nützlich, füllt den Kontostand.
3. **Manager-Kern:** Spielstand, eine Menüseite, eine Liga, Entwicklung.
4. **Tipps.**
5. **Ligen, Aufstieg, Stadion.**

## Ungeprüft

- Ob Bot-Rennen mit leicht verschiedenen Werten abwechslungsreich ausgehen.
- Ein ganzes Rennen mit vom Computer gefahrenem Spielersitz am echten Programm.
- Tickets außerhalb der Siegerehrung des Spiels gutschreiben. Der Shop bucht über eine Funktion des Spiels ab; ob
  derselbe Weg für Gutschriften nach Online-Rennen taugt, ist nicht ausprobiert.
- Wie schnell ein Rennen ohne Bild durchläuft, also wie lange "Überspringen" dauert.
- Ob die Computerfahrer Eigenbauten aus der Garage fahren.
