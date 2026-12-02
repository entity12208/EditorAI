# Contributing

Report bugs with the platform, game and Geode versions, reproduction steps, expected behavior and relevant errors. Check existing issues before proposing a feature and explain its use case. Keep changes focused and preserve unrelated local work.

## Toolchain

EditorAI builds against the **Geode SDK release selected by the build workflow**. Read [mod.json](mod.json) for game/loader compatibility and release metadata, [CMakeLists.txt](CMakeLists.txt) for the language standard, and [the build workflow](.github/workflows/multi-platform.yml) for bindings and Android NDK pins. These files are the source of truth; do not duplicate their changing values in documentation. Record the actual SDK and bindings commits with each validation run. Use the [official Geode documentation](https://docs.geode-sdk.org) for SDK APIs.

Set `GEODE_SDK` to the desired checkout. With the Geode CLI installed:

```sh
geode sdk update <sdk-ref-from-workflow>
geode sdk install-binaries --platform win
geode build --config RelWithDebInfo -- -DGEODE_DONT_INSTALL_MODS=ON
```

For Android, install the matching platform binaries and use `geode build --platform android64 --ndk /path/to/android-ndk`. Select the NDK specified by the workflow: its standard library must support the SDK dependencies. CI covers Windows, macOS, iOS, Android32 and Android64. Update bindings deliberately, check signatures and verify all affected targets. Do not substitute addresses from a different game build.

For an existing custom build directory, configure it with the intended SDK environment and build that directory explicitly. If the CLI does not select the requested directory, check the actual build path before trusting its package. Keep `GEODE_DONT_INSTALL_MODS=ON` for validation and install only the reviewed artifact intentionally.

## Validation

```sh
python3 tests/build_support.py
python3 -m unittest discover -s tests -v
git diff --check
```

The dependency setup reads the selected JSON library's declared dependency version and prepares its host-test headers; it does not alter the SDK or game. The tests compile production C++ helpers and exercise parsers, provider contracts, authoring, input/replay and recovery behavior. Configure the Geode build first to supply dependencies. `EDITORAI_TEST_DEPS` can select a particular build's `_deps` directory. Successful host tests and packaging do not establish device behavior, live-provider generation, native clears or feature quality. See [qualification limits](docs/status.md).

For game checks, preserve the user's profile and unrelated mods. Keep downloads, private profiles and captures outside Git. On Linux, launch the owned test executable with Proton/Wine and `WINEDLLOVERRIDES="xinput1_4=n,b"`; do not request a Steam game launch/update. Use a private display and an independent main-profile snapshot for agent tests. Mute only that copy through its game settings, create no extra audio driver, and do not hide or control the user's visible Steam launch.

## Code organization and review

Related helpers share domain headers:

- `generation_request.hpp`: requested duration and layout/decorated scope.
- `replay_input.hpp`: input plans, timing diagnostics, command clock and capture scheduling.
- `draft_review.hpp`: exact authored-object repetition and scenery coverage checks.
- `gameplay_plan.hpp`: gameplay intent, interaction-preserving edits and validation scheduling.
- `gameplay_analysis.hpp`: static gameplay analysis and authored input-score study.
- `reference_data.hpp`: bounded native source preparation and image evidence caches.
- `scene_composer.hpp`: scene compilation, detached previews and source proposals.
- `native_evidence.hpp`: native observation summaries and requirement decoding.

Keep independently useful engine, UI and physics components separate. Header consumers and executable tests must include the owning domain header directly.

Use Geode hooks, checked `Result` values and exception-free numeric parsing. Keep cocos objects on the game thread; file/network work and cancellation follow the existing owned-task patterns. Preserve buffered requests. Provider changes must support the actual tool, image and reasoning-continuation contracts and keep model pickers consistent with settings. Do not silently migrate saved choices.

Keep collision/trigger behavior separate from visual claims. Attach revision-bound runtime evidence when changing native behavior. Retain license notices and test fixtures; keep generated builds, saves, credentials and research downloads outside commits.

Use a focused branch and conventional commit messages. **Agents must ask before committing, pushing or merging.** Preparing changes or a review patch does not authorize those actions.
