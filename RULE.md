# Pebble Coding Rule

Pebble is an extreme minimalist kernel. Optimize for feature density and low source line count, but keep code readable and auditable.

- Implement the needed behavior in the fewest clear lines: small functions, compact control flow, no unused machinery.
- Prefer one well-shaped function or existing type/subsystem over wrappers, managers, frameworks, or speculative abstractions.
- Use readable golfing: remove repetition, avoid long boilerplate, combine only when clarity remains. Do not become deliberately obfuscated.
- Reuse existing APIs, structures, and conventions before adding new ones. One implementation may support several adjacent features where the cost stays low.
- Preserve an explicit memory, interrupt, scheduling, and ABI invariant. Correctness beats shaving lines.
- Keep code freestanding and kernel-sized. Avoid libc assumptions, dynamic runtime, dependencies, and general-purpose infrastructure.
- Add comments if they preserve an invariant or explain an unobvious constraint. Use `/* ... */`, never `//`. And it better be on same line as `define` of the function instead of a separate line.
- Make the smallest direct change;
