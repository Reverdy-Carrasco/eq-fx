# eq fx

An [open-field](https://github.com/LaP0573/open-field) pack for the OP-1 Field (OS 1.7.3). The mixer's EQ as an effect, for synth sounds, drum sounds and the master.

![The page of eq fx](docs/images/page.png)

*Captured in the op1emu emulator.*

## Use

Hold SHIFT and press T3, then choose EQ FX. On the mixer, the same keys put it on the master.

| Knob | Turn | Click |
|---|---|---|
| Blue | Low, 100 Hz | Band to the middle, and back |
| Ochre | Mid, 1 kHz | Same |
| Grey | High, 10 kHz | Same |
| Red | All three, toward CLEAN or MAX EQ | All three |

T3 on the page switches the effect off and on. LFOs can move the three bands.

- The mixer's own EQ is not touched: you can use both.
- With fx train, each wagon has its own EQ.
- Without the pack, a sound saved with eq fx plays with no effect.

## Install

The pack needs open-field's base pack (`base.pack`).

1. Copy [`out/eq-fx.pack`](out/eq-fx.pack) into `packs/`, in disk mode.
2. Restart the unit.

If the unit does not start, hold `Help` at boot to disable all packs, then delete the file.

## State

**Version 1, 29 December 2026. Validated on an OP-1 Field**, fx train excepted. In the [op1emu](https://github.com/atticusmas/op1emu) emulator with base 89:

- At the same settings, six seconds of tape through eq fx and through the mixer's EQ are the same bit for bit.
- fx train: two wagons on the master, each with its own settings.
- Runs next to 8 tracks, sidechain, master mod, out-in, tape tricks, radio settings and lfo.
- At most 13,700 cycles a block at the unit's timing.

## How it works

The pack changes no place of the firmware. The unit's EQ keeps all it remembers in an object handed to it, and the unit already runs two. The pack runs the same code on an object of its own at each place.

| Address | Role |
|---|---|
| `0x8d507030` | Makes the object |
| `0x8d506650` | Sets a band |
| `0x11a061e0` | Plays a block of 64 frames, in place |
| `0x8fca1ed2` | Asks for the mixer's settings to be saved |

**These are calls into the firmware from the audio thread, which open-field's guide advises against.** The three EQ functions allocate nothing, wait for nothing and log nothing. The firmware runs the last two on that thread itself, and the first one at the start. The save is asked from the display thread.

The effect stands on `cwo`, whose knobs have the EQ's range and steps. The page is made on the unit from its own `eq.svg` and `lfo_popup.svg`; the pack carries the instructions only.

## Build

In an open-field checkout with the open-xy toolchain, copy `examples/eq-fx/` into its `examples/`, then:

```bash
python3 -I tools/pack_build.py pictures \
    --recipe examples/eq-fx/recipe.json \
    --out examples/eq-fx/eq-fx_pictures.s
python3 -I tools/pack_build.py card \
    --recipe examples/eq-fx/recipe.json \
    --out examples/eq-fx/eq-fx_card.s
python3 -I tools/pack_build.py build3 \
    --recipe examples/eq-fx/recipe.json \
    --profile profiles/op1f-1.7.3.json \
    --out out/eq-fx.pack
```

`curve.h` is written by `make_curve.py`.

Built with open-field commit `f30430a` and open-xy commit `f10f6bd`.

No firmware binary is in this repository.

## License

MIT, see [LICENSE](LICENSE). By Reverdy-Carrasco, on top of [open-field](https://github.com/LaP0573/open-field).
