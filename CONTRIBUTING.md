# Contributing

Thank you for helping. Please keep to the [code of conduct](CODE_OF_CONDUCT.md).

## Without writing code

- **Tell us about your Echo.** Which model, and whether direct mode works on it, in
  [Discussions](https://github.com/rafaeljabbour/echo-direct/discussions). This helps most: we have only an Echo 2 and an Echo
  Show 8 (1st gen).
- **[Report a problem](https://github.com/rafaeljabbour/echo-direct/issues/new/choose).** The form asks for what we need. Keys and tokens never belong
  in it.
- **Security problems** go [here](https://github.com/rafaeljabbour/echo-direct/security/advisories/new), privately.

## Where a change belongs

Echo Direct is built on [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist). Ask: **would somebody who only uses Home
Assistant want it?**

| | Goes to | For example |
|---|---|---|
| Yes | [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist), as a pull request there. We merge its updates | the wake word, Bluetooth, the installer, support for a model |
| No | here | an AI service, live conversations, the AI's tools, the AI page |

[The architecture](docs/architecture.md) says why, and where each part is. For anything large, open a
[discussion](https://github.com/rafaeljabbour/echo-direct/discussions/categories/ideas) before you write it.

## Making a change

No Echo is needed for most of it: the tests run on a Linux PC (or WSL) against stand-ins of the AI services.

```sh
sudo apt install libopus-dev netcat-openbsd sbc-tools mksh
uv sync                                          # the tests' packages (https://docs.astral.sh/uv/)
make host-tests                                  # the PC build
make unit                                        # the C unit tests
.venv/bin/python tests/run.py direct direct-page # tests by name; -l lists them, without a name all of them run
make DEVICE=radar STUBS=1                        # it builds for an Echo; no Amazon firmware needed (NDK r21e in toolchain/)
```

GitHub runs all of it for every branch you push, also in your fork once you switch its Actions on. Wait for that before
you ask for a merge. A test that fails only now and then has a fault too: say so, do not just run it again.

[DEVELOPMENT.md](DEVELOPMENT.md) has every test, the other packages some need, and how to put a build on your own Echo.

## Describe the change

In the commit and in the pull request, in this order, so that somebody who was not there understands it in a year:

1. **The problem**, as a user meets it: "Holding both volume buttons did nothing on an Echo Show 8".
2. **The cause**, if it is a bug.
3. **What the change does**, and what it costs or leaves out.
4. **How you know it works**: the test that failed before, on which Echo you tried it, numbers where it is about speed,
   sound or how often.

The first line says the part and the effect, for example `direct: a reminder is spoken after a restart too`. One problem per
commit; a refactoring goes into its own.

## What we look for

- **Small.** One thing in a pull request, and nothing that is not needed yet. Look for code that does it already.
- **Tested.** A test that fails without the change. Tests wait for events, not for time.
- **True.** Say only what you tried: on which Echo, for how long. "On a PC only" is a good answer.
- **Ask what it can do, not what it is.** No special case for one Echo model or one AI in shared code.
- **Nothing secret, nothing of Amazon's.** No keys, no recordings, no firmware.
- **Said in plain words.** [CHANGELOG.md](CHANGELOG.md) and the page in [docs](docs/) change with what users see.

Using an AI to write code is fine, much of this project was. You are the author: read it, understand it, test it, and
say so in the pull request.

By contributing you agree that your work is under the [MIT licence](LICENSE).
