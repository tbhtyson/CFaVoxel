# QuadriVer: The future of versions
QuadriVer is a versioning system composed of 4 segments:
1. Breaking
2. Major
3. Minor
4. Patch
arranged in order, separated by dots. When a Version number changes, the ones after it **don't** roll over to zero. This differentiates between 5-day old unstable pieces of garbage (e.g. 57.1.2.3.4) and stable, battle tested programs (e.g. 1.57.39.5972).
## When to increment?
See this helpful chart:
```mermaid
flowchart TD
Breaking[Breaking]
Major[Major]
Minor[Minor]
Patch[Patch]

A[Great! How do I increment?] --> B[Does it externally effect other things that use the program's binary? Is an external interaction changed?]
B --> |Yes| Breaking
B --> |No| D[Does it break anything that relies on the source code's functions not changing output? Does it change the user's pre-existing interactive experience?]
D --> |Yes| Major
D --> |No| E[Does it fix a big bug? Is it a small piece of content with small changes?]
E --> |Yes| Minor
E --> |No| F[Does it fix a small bug?]
F --> |Yes| Patch
F --> |No| G[Ask the owner or somebody who is in charge of versioning!]
Breaking --> G
Major --> G
Minor --> G
Patch --> G
```
