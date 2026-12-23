# Surfaces: lacquer, velvet, wax and leaves

A table by a window with four things on it, whose materials have a clear coat, sheen, or light that passes through (D-361). The three balls each have a small
one in front with the same material without it. A lamp moves back and forth behind them. Open `samples/Surfaces` in the Project Hub and press Play, or
`ayana-player --project samples/Surfaces`.

* **Lacquer** has Clear Coat at 1: the window mirrors sharply in it, although the red below is rough.
* **Velvet** has a Sheen: light along its edge, where cloth's fibers stand up.
* **Wax** has Light Through, 0.4 deep: it glows where the lamp is close behind it. The shadow maps tell how thick it is there.
* **The plant's leaves** let light through too, in a yellower green. Every third one doesn't: compare them when the lamp is behind.
* It's written by `tools/samples/gen_surfaces.py`; the `sample_surfaces` test checks the files are what it writes and that playing it loads them
  without an error.
