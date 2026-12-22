Random file URLs against `ReadGrant::covers()`: does it let one through that an engine opens outside the grant?

```bash
qt-cmake -S . -B build -G Ninja && cmake --build build
node fuzz.mjs $PWD/tree raw.txt 200000 1     # makes the tree with links, writes texts and what an engine reads
build/fuzz raw.txt $PWD/tree                 # "OUTSIDE 0" is the pass
build/enc raw.txt > enc.txt                  # the same texts as loadFileUrl() hands them over
node href.mjs enc.txt ench.txt && build/fuzz ench.txt $PWD/tree
```

`engine.h` holds the reading of WebKitGTK; `fuzz.mjs` takes the URL rules from Node (WHATWG).
