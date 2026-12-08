# Publishing on the Geode index (Geode store)

**Vietnamese: [SUBMIT_TO_INDEX.vi.md](SUBMIT_TO_INDEX.vi.md)**

## Three things to get right first
1. **Id and author.** The index wants ids like `<your-name>.<mod-name>`. Right now the mod uses Eclipse's id (`eclipse.ffmpeg-api`) so that Echo and XdBot recognise it, which means it cannot be published like this. For your own id run `scripts/set-mod-id.py <your-name>` (it also adds `incompatibilities` with the original). Consequence: mods that **require** `eclipse.ffmpeg-api` (XdBot does) will not accept this mod; mods that use `FetchVTableEvent` (Echo, Eclipse) still work.
2. **Licence.** The build contains FFmpeg and libx264, so the whole binary is **GPL-2.0-or-later**: public repository, a licence file, keep `THIRD_PARTY.md`. The repository's `LICENSE` is MIT, which does not match that. The `include/*.hpp` files are the public headers of the original FFmpeg API, kept for compatibility; `src/` is a rewrite. **Check the licence of `EclipseMenu/ffmpeg-api` and ask the Eclipse team** before publishing; sending the fixes to their repository is the cleaner way.
3. **Public repository** and in `mod.json`: `"links": { "source": "https://github.com/<you>/<repo>" }`.

## Steps
1. Build the `.geode` (BUILD_GUIDE.md) and test it on a real device: picture, sound, `END: OK` in the log.
2. Create a GitHub **Release** (tag equal to the `mod.json` version, for example `v2.4.0`) with the `.geode` attached.
3. With the Geode CLI:
```bash
geode index login
geode index mods create <direct-download-link-of-the-release-.geode>
geode index mods pending
```
   Later versions: `geode index mods update <link-of-the-new-.geode>`. `geode index mods published` lists accepted mods.
4. The Geode team reviews it before it shows in the store; follow their feedback.
5. Every release: raise `version` in `mod.json` and add an entry to `changelog.md`.

*The commands come from the Geode CLI source; I could not read the index rules page, so compare with the Geode documentation before submitting.*
