# Callback transfer investigation — 2026-12-03

## Question

Does the callback pointer stored from GOT slot `0x01275044` (word `0x00B94775`, Thumb entry `0x00B94774`) reach the suspected indirect call at `0x00B8BEE0`?

## Confirmed static facts

1. At `0x00B8D246`, the constructor loads the GOT slot into R1 and passes it to `0x00B8CB20`.
2. `0x00B8CB20` preserves incoming R1 in R9 and stores it as the first word of the bind object at `0x00B8CB60` (`STR R9,[R6],#4`).
3. At `0x00B8D298`, the constructor calls `0x00B8D0E0` with R0 pointing to a destination temporary and R1 to the source callable object.
4. `0x00B8D0EA` loads the first word of that source object into R2. The routine copies the callable fields and, on its allocation path, writes the saved first word into the newly allocated object at `0x00B8D1A2`.
5. A separate thread-data constructor at `0x00B8C480` allocates a `0x8C`-byte object, sets its vptr to `0x01265C60`, and stores a value extracted from its callable argument at object offset `+0x74` (`0x00B8C54A`).
6. The vtable word at `0x01265C68` is `0x00B8BE7D`, a Thumb pointer to `0x00B8BE7C`. That routine loads `R8=[R4,#0x74]` at `0x00B8BE8E` and invokes it with `BLX R8` at `0x00B8BEE0`.

## Important separation / unresolved link

The vtable and `+0x74` dispatch path is real static code, but it has **not yet been proven to be the same thread-data instance produced by the `0x00B8D246 → 0x00B8CB20 → 0x00B8D0E0` chain**.

The thread-data constructor at `0x00B8C480` is called from `0x00B8CFFE`, inside `0x00B8CEAC`. The callback wrapper `0x00B94774` calls `0x00B8CEAC` at `0x00B947AC`, meaning that wrapper starts or constructs a further thread path. This nested path must not be mistaken for proof that `0x00B94774` itself is the function pointer stored at `+0x74` in that nested thread object. The callable argument at `0x00B8CFFE` still needs its first-word provenance resolved; prior notes identify `0x00B8E6C4` as another candidate target, but that identity is not established here.

## Verdict

- `0x00B94774` → bind-object first word: **CONFIRMED statically**.
- bind-object transfer through `0x00B8D0E0`: **CONFIRMED statically**.
- thread-data vtable slot `+8` → `0x00B8BE7C`: **CONFIRMED statically**.
- `0x00B8BE7C` loads callback from `this+0x74` and executes `BLX R8`: **CONFIRMED statically**.
- the exact same `0x00B94774` pointer reaching that `BLX` through the same object instance: **NOT YET PROVEN**.
- runtime invocation on device: **NOT TESTED**.

## Next discriminating step

Trace the object passed as R1 to `0x00B8C480` at callsite `0x00B8CFFE`. Resolve its first word backward through `0x00B8CEAC` / `0x00B8CD48`. Separately trace the object created from `0x00B8D0E0` through `0x00B9202C` and the thread-start path. Compare the exact callback pointer and object layout before claiming they converge.
