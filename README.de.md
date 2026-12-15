# M3 evcc

Ein Knopf für einen [evcc](https://evcc.io)-Ladepunkt auf einem Tessera-Bildschirm, im Material-3-Stil der anderen
M3-Kacheln. Ein Tippen ändert, wie das Auto lädt; das Symbol zeigt, wie es gerade lädt:

- **Netz** (ein Strommast): evccs Modus `now`, volle Leistung, woher sie auch kommt.
- **Sonne** (eine Sonne): evccs Modus `smart` ohne Preisgrenze, also nur Überschuss aus der Solaranlage.
- **Preis** (ein Euro-Zeichen): evccs Modus `smart` mit gesetztem Smart-Cost-Limit des Ladepunkts, also Sonne und
  zusätzlich Netz, sobald der Preis das Limit erreicht oder unterschreitet.

Ein Tippen wechselt Netz → Sonne → Preis → Netz. Neben dem Symbol steht, ob das Auto angesteckt ist, dazu sein
Ladestand und die Ladeleistung, grün, solange das Auto lädt; auf einer Kachel mit Platz zeigt ein Balken am unteren Rand den Ladestand.

## Einrichten

1. Das Plugin in Tessera einem Bildschirm hinzufügen. Der Bildschirm wird einmal neu gebaut.
2. Unter Layout die Kachel **Lademodus** aus der Gruppe Plugins der Bibliothek platzieren.
3. Im Inspektor **Aus einem Gerät füllen** wählen und das Ladepunkt-Gerät der evcc-Integration nehmen: Das füllt
   **Modus**, **Stecker**, **Ladestand** und **Ladeleistung**. Oder jedes davon selbst wählen.
4. Für den Preismodus **Preisladen** wählen: einen Schalter, der das Smart-Cost-Limit des Ladepunkts eingeschaltet
   setzt und ausgeschaltet löscht. Ohne ihn wechselt ein Tippen nur zwischen Netz und Sonne. Ein Template-Schalter
   genügt, etwa über evccs MQTT-API:

   ```yaml
   value_template: "{{ has_value('number.evcc_garage_smart_cost_limit') }}"
   turn_on:
     - action: number.set_value
       target: { entity_id: number.evcc_garage_smart_cost_limit }
       data: { value: 0.27 }
   turn_off:
     - action: mqtt.publish
       data: { topic: evcc/loadpoints/1/smartCostLimit/set, payload: none }
   ```

5. Der Kachel einen Namen geben (etwa den des Autos), wenn er in der obersten Zeile stehen soll.

## Gut zu wissen

- Der Bildschirm muss Aktionen ausführen dürfen. Ein Tippen zeigt den neuen Modus sofort und schickt ihn an Home
  Assistant; lehnt Home Assistant ab oder antwortet nicht, springt die Kachel auf den alten Modus zurück.
- evcc vor 0.300 kennt `pv` und `minpv` statt `smart`: Die Kachel nimmt, was die Modus-Auswahl anbietet, und zeigt
  `minpv` als Sonne.
- Im Modus `off` zeigt die Kachel einen ausgesteckten Stecker; ein Tippen schaltet auf Sonne.
- Wer vom Preismodus auf Netz wechselt, behält das Limit; das nächste Tippen auf Sonne löscht es.
