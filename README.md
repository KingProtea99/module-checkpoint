# Checkpoints (MealKit module)

Respawn points reached in order, and the way back to them after a fall, for [MealKit](https://github.com/MealKit-Engine/MealKit) games. Docs: [docs/index.md](docs/index.md).

```
tools\module.ps1 add -Project <your project> checkpoint
```

Tests (not copied into projects): `cmake -S tests -B build/tests -G Ninja -DMEALKIT_ROOT=<engine> -DMEALKIT_HEADLESS_ONLY=ON`, then build and run `checkpoint_tests`.
To publish: push a `v<version>` tag that matches `version` in `module.txt`, then add `entries/checkpoint.txt` to [MealKit-Modules](https://github.com/MealKit-Engine/MealKit-Modules) in a pull request.

MIT license.
