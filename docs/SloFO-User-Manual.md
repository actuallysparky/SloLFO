<!-- {"canonical_sha256": "97e2d5981dbe9c9dcb6881a570d498565c13d555770825b85b0183a6f912302b", "canonical_source": "engineering:SloLFO/user-manual", "editing": "Edit the canonical Obsidian source; regenerate this copy.", "generated": true, "vault_commit": null} -->

# SloFO
**User manual · firmware 2026.12.29.1 · Hive Mind Synthesis**

SloFO is an 8 HP Eurorack LFO with one knob, three outputs, and a bear’s sense of urgency. One cycle can take a minute. It can also take 64 months, which is a respectable nap. A SloFO month is exactly 30 days. The bear has declined to learn February.

## Install it

Turn the case off before connecting the power ribbon. Match the red stripe to **−12 V** on the module and at the bus board; check both markings. Secure the module to the rails before powering it up. Start your first patch with the receiving module’s CV amount turned down.

## One knob, four time scales

**Turn** to set the pace. Clockwise takes longer; counterclockwise brings it closer. Keep turning past the top of a scale and SloFO steps into the next one. You can walk from a minute to 64 months without lifting your paw. The bear has time.

**Tap** still chooses a unit directly. Check the color before you turn. In cyan, one click adds a minute. In violet, one click adds a month. Same knob. Considerably more commitment.

| Unit | Color | Period | One detent |
|---|---|---|---|
| Minutes | Cyan | 1–60 minutes | 1 minute |
| Hours | Green | 1–24 hours | 1 hour |
| Days | Amber | 1–64 days | ½ day |
| Months | Violet | 1–64 months | 1 fixed 30-day month |

When you reach the top, one more click changes both the scale and the setting:

| From here | One more clockwise click |
|---|---|
| 60 minutes | 2 hours · green |
| 24 hours | 1½ days · amber |
| 64 days | 3 months · violet |

Turn back to retrace the same crossings. The range ends at one minute and 64 months; your paw can keep turning, but the setting stays put.

Tap to choose a unit without changing the period, then turn to adjust it. Clockwise takes longer; counterclockwise takes less. The cycle keeps moving without starting over.

Minutes and Hours fill around like a clock; Days and Months fill across and down like a calendar. Change scales and the new color follows that motion, reversing when you turn back. Keep turning—the outputs keep going.

## Three shapes, one phase

All three outputs run simultaneously. They share a period and a phase, so changing the period doesn’t put the jacks on different clocks.

- **Sine:** Smooth bends and gentle turns. Let a filter open at a bear’s stroll, or send it wandering across the stereo field.
- **Triangle:** Even slopes with firmer corners. Try effect depth or an attenuverted pitch input.
- **Square:** High for the first half of a cycle and low for the second. Try alternating two patches on a voltage-controlled switch. At long periods this is a very long gate, not a short pulse.

Hold the encoder for about **half a second** to preview the voltage mode. Release then to leave it unchanged. Keep holding for **two seconds total** to switch all three jacks. Turning while you hold cancels the hold gesture.

| Mode | Sine and Triangle | Square | Mode preview |
|---|---|---|---|
| Unipolar | Nominal 0 to +5 V | 0 / +5 V | Blue upper half |
| Bipolar | Nominal −5 to +5 V | −5 / +5 V | Blue upper half, red lower half |

Changing modes can jump the voltage at the receiving input. If you’re patching a gate-only input, start with unipolar Square and follow the receiving module’s input limits.

## What happens when you leave

SloFO saves the period, phase, voltage mode, and selected unit to onboard memory about once a second. On a normal power cycle, it resumes from the last completed save. If you turn off the case for lunch, the phase takes lunch with you. It waits right where you left it, then gets back to work when you power up. It does not ask for a bite.

## The lower-right status pixel

| Color | What it means |
|---|---|
| **Amber** | The bear dug up an older valid save. You can keep patching; check that it restored the settings you expected. |
| **Red** | The module detected a storage fault. The red dot stays lit while the fault is flagged. Don’t count on settings surviving a reboot. If red comes back after restarting, note what you saw and call a bear. He’ll hug your module back to good health. |
| **Magenta** | The bear couldn’t find a valid save. Check the current settings before relying on the old patch timing. |

Amber and magenta fade out within about **10 seconds** of appearing. At months-long settings, a motionless-looking phase dot is normal for quite a while. If you suspect an output isn’t changing, move to Minutes, set a one-minute period, and try Sine and Square separately into a known good destination.

## Your first minute in the den

1. Patch **Sine** to a filter cutoff CV input. Start with the filter’s CV amount turned down, then bring it up until you can hear the sweep.
2. Tap the knob until the **cyan** Minutes quadrant is selected. Turn counterclockwise until the setting stops changing. That’s one minute, even if your paw keeps turning the knob.
3. Give the display a moment to return to the white phase dot. To hear the halfway point, run a steady sound through a VCA and patch an ADSR with some sustain into the VCA’s CV input. Patch unipolar **Square** into the ADSR’s Gate input. The sound opens at the start of the cycle and begins to release 30 seconds later. This is the fast demonstration.
4. Once you’ve heard a whole cycle, try an hour. You’ve proved it moves. You don’t have to keep looking at it. In fact, SloFO would find it uncomfortable if you stared at it for days on end.
