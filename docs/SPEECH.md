# Speech

HID-Fi Companion turns speech into text on your own computer: what you say to your phone (the microphone on the dashboard) and what you say
to a Mini. Nothing of it leaves the computer, nothing is fetched, it works without the internet.

[TinyASR](https://github.com/dkaraush/tinyasr) does the work (Apache 2.0, plain Rust). Why, and what it replaced: D-90 in [DECISIONS.md](DECISIONS.md).

| | |
|---|---|
| Where it is | `companion/vendor/tinyasr`: an exact copy at one commit, never edited by hand |
| Which one it is | `companion/speech.json`: the commit, the models, and a fingerprint (SHA-256) of each |
| Who knows it | only the crate `companion/crates/hidfi-stt` (`Stt`: words with their times, `Finder`: where somebody speaks) |
| The model | 38 MB, part of the app; not in git: `python3 tools/speech.py fetch` brings it once, and a build stops without exactly that one |
| Memory | 57 MB while somebody speaks, nothing ten minutes later |

## A newer TinyASR

```bash
python3 tools/speech.py news        # what is new: every change since ours, and new models
python3 tools/speech.py update      # take it: the source, the English model and the finder, all checked
python3 tools/speech.py compare     # the same recordings to the old engine and the new one; says what is worse, or that nothing is
```

`compare` is what decides. It measures requests in six computer voices, two requests with a pause between them, "Hi ESP" from slow to quick
with the hum of a room, talk that is no call, and 600 requests of real people (fetched from a public research set for the measurement, and
deleted). When nothing is worse: the whole test suite, as for every change. When something is: `git checkout companion` puts the old one back.

`update` chooses the English model by TinyASR's own rule (its INTEGRATION.md), refuses another licence, and takes only what the engine is built from.
If its interface changes, one file has to follow: `companion/crates/hidfi-stt/src/lib.rs`. `tools/dep_watch.py` reports its security notices.

## Measured (2027-01-02, MacBook Pro M3 Pro)

| | Whisper base.en (up to v6.0) | TinyASR 82df8aa |
|---|---|---|
| 600 requests of real people, words wrong | 26.3 % | **18.0 %** |
| ... exactly right | 228 | **278** |
| Two requests with a pause, half of it lost | 6 of 300 | **1** |
| "Hi ESP" noticed, natural computer voices | 369 of 378 | **376** |
| ... words of the request wrong | 5.3 % | **4.3 %** |
| ... requests exactly right | **334** | 332 |
| Sounds like the call, taken for one | 95 of 540 | **65** |
| Real talk taken for a call | 0 of 778 | 0 |
| One request | 130 ms, with the graphics chip | **25 ms**, without |
| Memory while it is used | 278 MB | **57 MB** |
| To be fetched at the first start | 148 MB | **nothing** |

**What we learned about it**
- Its model for English, Russian and Ukrainian is the right one for English. The one for English, Spanish, Italian and Portuguese is better with computer voices and worse with people.
- Names to listen for help a lot with "Hi ESP" (344 of 378 calls without, 374 with). They are single names, not sentences. Too strong (3 and more) they appear where nobody said them.
- It takes the sound as it is. Silence added at either end, more threads than four or a wider search bring nothing.
- It is weaker than Whisper with the robot voices of the 1980s. Nobody sounds like that.
- It has few tests of its own, and words that were dropped are fixed there almost daily: so our measurements are the safety net, and nothing is taken without them.
- Its sense of when somebody has finished is not used: it says yes to 92 % of whole requests, and to 59 % of the same requests cut off in the middle. A Mini would interrupt people.
- The crate on crates.io (0.1.0) is older, and GPL. We take the source from GitHub.
- Its open security report (issue 176) is about model files and texts from strangers. Here both come from the app itself; names are limited in number, and a fault in the engine ends one sentence, not the app.

**Possible next**: other languages (75, a model of 30 to 38 MB for each group), words appearing while you speak.
