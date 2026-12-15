# M3 evcc

A button for one [evcc](https://evcc.io) loadpoint on a Tessera screen, in the Material 3 look of the other M3 tiles.
Tap it to change how the car charges; the icon says which way it charges now:

- **Grid** (a transmission tower): evcc's mode `now`, full power from wherever it comes.
- **Solar** (a sun): evcc's mode `smart` with no price limit, so only surplus solar.
- **Price** (a euro sign): evcc's mode `smart` with the loadpoint's smart cost limit set, so solar plus the grid
  whenever the price is at or below the limit.

A tap steps grid → solar → price → grid. Beside the icon the tile says whether the car is plugged in, and shows its
state of charge and the charging power, green while the car charges; on a tile with room, a bar along the bottom shows the state of charge.

## Set up

1. Add the plugin to a screen in Tessera. The screen builds once.
2. In Layout, place the **Charging mode** tile from the library's Plugins group.
3. In the inspector, choose **Fill from a device** and pick the loadpoint's device of the evcc integration: that fills
   **Mode**, **Plugged in**, **State of charge** and **Charging power**. Or choose each of them yourself.
4. For the price mode, choose **Price charging**: a switch that sets the loadpoint's smart cost limit when on and
   clears it when off. Without one, a tap switches between grid and solar only. A template switch does it, for
   example with evcc's MQTT API:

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

5. Give the tile a name (such as the car's) if you want it on the top line.

## Good to know

- The screen must be allowed to perform actions. A tap shows the new mode at once and sends it to Home Assistant; if
  Home Assistant refuses or does not answer, the tile goes back to the mode it had.
- evcc before 0.300 has `pv` and `minpv` instead of `smart`: the tile uses whichever the mode select offers, and shows
  `minpv` as solar.
- In the mode `off` the tile shows an unplugged plug; a tap goes to solar.
- Leaving the price mode for the grid keeps the limit set; the next tap to solar clears it.
