# EditorAI

Describe a Geometry Dash level, let your chosen AI plan and build it, then review the staged result in the editor. EditorAI supports generation, follow-up edits, online reference research, native playtest observations and scene-based decoration. Feature-quality full-length generation remains an unfinished goal; see [status and validation](docs/status.md).

## Install

Use a `.geode` package from the [releases](https://github.com/entity12208/editorai/releases) that matches your game and Geode installation. Install it through Geode's manual install control, then restart the game. [mod.json](mod.json) declares source compatibility; [CONTRIBUTING.md](CONTRIBUTING.md) explains building with the selected SDK.

EditorAI is distributed outside the Geode index because the index guidelines prohibit generative AI object placement.

## Open and configure

On desktop, press **E** to toggle the chat panel. Mobile uses the floating **AI** control and native Cocos studio; desktop can also select that interface. Settings contain the provider, model, credentials and creation options. Native Paste buttons support prompts, follow-ups and provider fields.

Choose Gemini, Claude, OpenAI, OpenRouter, Mistral, Hugging Face, DeepSeek or Groq for hosted inference. Ollama, LM Studio and llama.cpp use a running local or remote server. A custom OpenAI-compatible service and a manual copy/paste workflow are also supported. Enable **Use Platinum** under Ollama to use the community service when available.

[Provider setup and compatibility](docs/providers.md) explains model selection and endpoint requirements. Settings show the available presets, and [mod.json](mod.json) defines defaults. Existing saved choices are preserved when defaults change. Local models must be installed on the selected server before use.

## Build and review a level

1. Start a conversation and choose the target level. Describe the intended difficulty, length, gameplay and visual theme.
2. Let the AI inspect, plan, build and test. Replies are buffered; model text and tool results appear after each response. Planning and Markdown are supported, and the AI can consult subagents without a separate enable switch.
3. Keep the target editor available for placement and native playtests. Closing the chat panel does not cancel the request.
4. Inspect the draft and available renders/playtest evidence. Use Accept/Keep, Edit or Discard as appropriate. Stop cancels ongoing work and leaves already staged content reviewable.
5. Continue with edits, a read-only plan, or a question. Saved chats and draft snapshots support recovery; they do not recreate a running engine after a restart.

Generated or modified levels retain an EditorAI provenance marker. The online badge indicates AI involvement, not verified gameplay or artistic quality. Its display setting does not erase the marker.

## Documentation

- [Status, validation and remaining work](docs/status.md)
- [Providers and model selection](docs/providers.md)
- [Authoring, scenes, triggers and native review](docs/authoring.md)
- [Level-design principles and research](docs/level-design.md)
- [Errors and troubleshooting](docs/error-codes.md)
- [Contributing and building](CONTRIBUTING.md)

Model publishing lives in the [EditorAI-Geode organization](https://huggingface.co/EditorAI-Geode/); community-service source is in [EditorAI Platinum](https://github.com/entity12208/editorai-platinum). Report problems through [GitHub issues](https://github.com/entity12208/editorai/issues), including the game/Geode version, platform, reproduction steps and relevant errors. Remove credentials and private prompts from shared logs.

<<<<<<< HEAD
Every option in the panel has a hover tooltip explaining what it does.

While it works, the AI can analyze your level's **song** (BPM + waveform) to sync gameplay to the music, keep **scratch memory** between generations, and set itself a **goal with a task checklist** that it grinds through until done — watch the checklist tick off in the status line and session log.

## Fine-tune your own model

Join the [HuggingFace org](https://huggingface.co/EditorAI-Geode/) to publish models trained on EditorAI datasets.

## Support

Found a bug or have an idea? [Open an issue](https://github.com/entity12208/editorai/issues) or [fork the repository](https://github.com/entity12208/EditorAI/fork).
You can also check to see if there is a [fork](https://github.com/entity12208/editorai/forks) where the bug is fixed.
=======
You can also [fork the repository](https://github.com/entity12208/EditorAI/fork) or check [existing forks](https://github.com/entity12208/editorai/forks) for bug fixes.
>>>>>>> eaa001e (Yet another big update.)
