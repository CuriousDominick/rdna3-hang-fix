# Known hang causes

Hashes are the same across bogdy, larp, vodka-rdna, jaxe and Darner. Mesh hashes are shortened where only the
short form has been seen in logs.

## Fixed

### Conservative raster (psohook cons0)
- mesh `38ad582f523fd7cf` + pixel `d42a2d8a9d2c954a`: power lines. Conservative raster on, plus a crossfade discard.
  Named in DRED on bogdy and larp. Fixed by turning conservative raster off on this pipeline only.

### LOD-crossfade shaders (replacement pixel shaders)
- mesh `8f690b0f5dbbce02` + pixel `271a87c54ac648a5`: trees/foliage. Named in DRED (log pile by the lake, breaking trees).
- mesh `7f7b42a21c8e68e3` + pixel `b5640b1075483a54`: named in DRED (lumber yard, stadium reports).
- mesh `9bfc2a16c35cb95b` + pixel `6590393ed93ff071`: in the hung list at the Jellyfish part of Island Dreams (vodka-rdna).
- mesh `3ce15f2b` + pixel `ef111e39488b7561`
- mesh `82585ef9bcdc4f9f` + pixel `794198ca2f7c9b67`
- mesh `41746154` + pixel `1b76a3859a228436`
- mesh `bad29c92` + pixel `26319e68357cef57`
- mesh `3a087a87` + pixel `89069e131eabee03`
- mesh `9dba6712` + pixel `35625827a266650a`
- mesh `99c292b3` + pixel `d5bd4e47430e3b15`
- mesh `f9fd1dbc` + pixel `04c03f1fbca6e95a`
- mesh `9e3584ab` + pixel `b8df138593588098`
- mesh `4e12d1e7c112dfc2` + pixel `a5650efaef2741c6`: docks / cargo ship area. Named in DRED on bogdy (Operation Savage Glory save)
  and 4 times on another RX 7900 XT across larp/jaxe/Darner. Also the third hash in the vodka-rdna skip list that stopped the
  (110, 300, 3) hang. Added Dec 20, still being tested.

All 13 use the same interleaved-gradient-noise dither compare feeding the `discard`. `a5650efa` also has a normal alpha cutout,
which is kept.

## Seen, not fixed yet
- mesh `04b9be3756e8f41c` + pixel `1af4a50c7fb40c97`: DispatchMesh (not indirect), named once (RX 7900 XT, larp-family build).
- mesh `06a8af4c912176a2` + pixel `d36148c34da53e8c`: named once. jaxe already leaves this pipeline out as an AMD crash workaround.
- Jellyfish part of Island Dreams: hung in an indirect draw in a list that also contains pixel `59b1ba494f18c894`. Not identified yet.

Got a crash report that names a draw not on this list? Open a hang report.
