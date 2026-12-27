# Security

## Found a hole?

Tell us in private, with [this form](https://github.com/rafaeljabbour/echo-direct/security/advisories/new), not in a public issue. Only the maintainer reads it.

Say what you found, on which version (the settings page shows it) and which Echo, and how to make it happen. A guess is welcome too: say that it is one.

## What you can expect

- An answer within a week: whether we see it too, and what we will do about it.
- A fix in a release, and your name in its notes if you want that. Please keep it to yourself until then, for 90 days at most.
- No bounty: there is no money in this project.

## What counts

Anything that gets somebody else's code or commands onto an Echo or onto the PC it is set up from; that gives away a
key, what is said in the room or what the Echo remembers; or that makes the Echo do something its owner did not ask for.

- **The newest release** is the one that gets fixes. Update first: the settings page offers it.
- **A fault in [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist)'s part** goes here too. We fix it and tell its author in private.
- **Known limits** are in [docs/SECURITY.md](docs/SECURITY.md), with the reasons: the settings page is plain HTTP, the
  Echos of one network trust each other in everything, and whoever has the Echo in their hands has its keys.

## Where the Echo's software comes from

- **Releases** are built and signed by GitHub Actions from this repository. An Echo installs only what carries that signature, or that of the key the setup made on your
  own PC (`secrets/update.key`: keep it). Nothing is installed until somebody presses Install, and an older release is not taken.
- **The setup on the PC** (`install.sh`) has no signature: it trusts GitHub, as every `curl ... | bash` does. Read it first if you like; `--dry-run` shows every step and runs none.
- **Plugins**, off unless you switch them on, come from the original project's list and are checked against its key.
- **Code of others** that is built in is listed in `tools/third-party.py`, which looks for newer versions every month.
