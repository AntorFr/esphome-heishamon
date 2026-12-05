# Status — esphome-heishamon

> MàJ : 2026-12-05

**Thermostat d'ambiance `type: room` (branche `feature/room-compensation`, 2026-11-03,
NON poussée, NON flashée ; compile avec la config de l'appareil sous ESPHome 2026.11.2
le 2026-12-05).** But : remplacer le thermostat Netatmo (contact tout-ou-rien
sur l'entrée « thermostat externe ») par une loi d'eau pure corrigée par la température
d'une pièce. Le climate a pour consigne et mesure des températures **de pièce** ; la PAC
reste sur sa courbe et seul le décalage (TOP27, ±5 K entiers) bouge : PI (gain 2 K/K,
intégrale 4 h, anti-windup), hystérésis 0,2 K, au plus une écriture / 15 min. Au-delà de
la portée du décalage (décalage à −5 et pièce ≥ consigne + 1 K) la zone est coupée
(`request_zone_demand(OFF)` → *DHW only* si l'ECS est active, l'ECS continue), puis
relancée sous la consigne ou après 6 h ; ≥ 30 min entre deux bascules ; la pause survit
au reboot. Température perdue (NAN / 30 min sans valeur) → décalage 0 et chauffage relancé.
Préréglages Confort / Éco / Absence + « Hors-gel ». Changement de mode fait ailleurs
(télécommande…) suivi après 2 min. Maths isolées dans `room_compensation.h`, testées sur
l'hôte (`tests/test_room_compensation.cpp`, job CI « Host Unit Tests »). Doc :
`docs/CLIMATE.md` § Room Compensation. Compilé sans warning (ESPHome 2026.10.0) :
example-full-featured, example-esp8266, et la config de l'appareil.
**À valider sur la PAC réelle** : `SetZ1HeatRequestTemperature` (décalage, négatif
compris) n'a jamais été vu sur la PAC. La bascule *Heat+DHW* ↔ *DHW only*, elle, a
marché le 2026-11-30 (jour rouge, piloté depuis Home Assistant).
**Mise en service prête (2026-12-05)** : PAC passée en sonde zone 1 « Température eau »
à la télécommande le 2026-12-02 (le Netatmo n'agit plus, loi d'eau seule depuis) ;
Home Assistant prêt sur sa branche `chauffage-heishamon` (température de référence
`sensor.temperature_de_reference_chauffage`, réglages, jours rouges) ; config de
l'appareil en brouillon (`~/Dev/Home-AssistantConfig/.agent/esp-heishamon.draft.yaml` :
climate « Thermostat maison », presets 19/18/12/8, ancien climate eau et number
« Consigne chauffage zone 1 » retirés).

**État :** Composant compatible protocole HeishaMon v4.1.6. **Mode actif EN SERVICE,
commandes SET validées sur la PAC réelle** (2026-08-11) : SetQuietMode ✅,
SetForceDHW ✅ (TOP2 confirmé), SetDHWTemp ✅ (60→61→60 confirmé par TOP9).
PAC : WH-ADC1216H6E5 (All-In-One T-CAP 12 kW, TOP92 `E2 CF 0B 75 09 12 D0 0C 05 11`).
**Climate refait (2026-10-22)** : en loi d'eau, TOP27 est un décalage ±5 (d'où le
« Chauffage 0 °C ») → le thermostat affiche courbe(T ext) + décalage et convertit la
consigne en décalage ; Heat/Off pilotent enfin SetOperationMode/SetZones/SetHeatpump
(c'étaient des stubs). PAC réelle : loi d'eau, sonde zone 1 = température eau (thermostat externe jusqu'au 2026-12-02),
courbe 60 °C@-5 / 40 °C@15. TOP42 suit la cible ECS pendant la production d'ECS
(60 °C lu) → inutilisable comme consigne de zone. Fixes de la campagne : troncature buffer commandes
(20 → 110 o), cadence optional PCB, switches pilotables, `tx_enable_pin` (GPIO5),
**mapping des numbers** (7 noms de commandes inventés → vrais noms de la table ; 9
contrôles sans équivalent protocole supprimés — ils échouaient en silence).

**☠️ Gotcha bus (résolu 2026-08-11) :** le port CZ-TAW1 de la carte HeishaMon est
**couplé électriquement au bus CN-CNT**. L'ancien HeishaMon resté branché dessus a
d'abord parasité le bus en maître (polls 5 s, collisions → nos queries timeout), puis
l'a **bloqué net** une fois passé en listen-only (driver désactivé pendu sur la ligne
→ plus aucune réponse de la PAC, même à nous). Fix : le débrancher physiquement.
Documenté dans le README (section Hardware Wiring).

**Limitation connue :** le mode DHW Eco/Powerful n'est **pas pilotable** via CN-CNT
(aucune commande upstream) — le water heater log un warning « Unknown command:
SetDHWMode » si on change le mode ; seuls OFF (SetForceDHW=0) et la consigne
(SetDHWTemp) agissent.

**Gotcha carte HeishaMon ESP32 (résolu 2026-08-10) :** premier passage en actif =
silence total de la PAC (queries émises, zéro octet reçu). Cause : le driver TX vers
le CN-CNT est **gaté par GPIO5** (`ENABLEPIN` dans le firmware upstream — HIGH = actif,
LOW = listen-only) et notre firmware ne le pilotait pas. Fix : option `tx_enable_pin`
du composant (pilotée selon `listen_only`), `tx_enable_pin: GPIO5` dans le YAML device.

**Prochaines étapes :**
- [ ] Flasher le thermostat de la maison et valider l'écriture du décalage sur la PAC (journée douce, quelqu'un sur place)
- [ ] Fusionner la branche dans `dev`/`main`, puis repasser l'appareil sur `ref: main`
- [ ] Implémenter le forwarding proxy vers le port CZ-TAW1 (uart2 GPIO8/9, comme l'upstream) si l'ancien HeishaMon doit resservir de moniteur
- [ ] Compléter la table de commandes depuis l'upstream (SetSmartGridMode, SetZ*RoomTemp/WaterTemp…) pour ré-offrir proprement les contrôles retirés de number.py
- [ ] Implémenter le décodage des trames « extra » (0x21) et optional PCB (0xF1) — TODO dans `on_protocol_data_received`
- [ ] Taguer une release vX.Y.Z pour épingler les devices (actuellement `ref: dev`)
