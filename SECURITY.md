# Security

## Found a hole?

Tell us in private: on GitHub, **Security › Report a vulnerability**
([this form](https://github.com/rafaeljabbour/echo-direct/security/advisories/new)). Only the maintainer reads it.
Please do not open a public issue for it.

Say what you found, on which version (the settings page shows it) and which Echo, and how to make it happen. Something
you only suspect is welcome too: say that it is a guess.

## What you can expect

- An answer within a week. This is one person's project, so not within a day.
- We tell you whether we see it too, and what we will do about it.
- A fix in a release, and your name in its notes if you want that.
- We ask you to keep it to yourself until that release is out, and for 90 days at most.

There is no bounty: there is no money in this project.

## What counts

Anything that gets somebody else's code or commands onto an Echo or onto the PC it is set up from; that gives away a
key, what is said in the room or what the Echo remembers; or that makes the Echo do something its owner did not ask for.

- **The newest release** is the one that gets fixes. Update first: the settings page offers it.
- **The original project's part.** Echo Direct is built on
  [echo-dot-assist](https://github.com/Gamer92000/echo-dot-assist). A fault in the part that is theirs: report it here
  all the same. We fix it here and tell its author in private.
- **Known limits** are in [docs/SECURITY.md](docs/SECURITY.md), with the reasons: the settings page is plain HTTP, the
  Echos of one network trust each other in everything, and whoever has the Echo in their hands has its keys.

## Where the Echo's software comes from

- **Releases** are built and signed by GitHub Actions from this repository (`.github/workflows/build.yml`). An Echo
  installs only what carries that signature, or the signature of the key that the setup made on your own PC
  (`secrets/update.key`: keep it). Nothing is installed by itself: somebody presses Install, on the settings page or
  in Home Assistant, and an older release is not taken.
- **The setup on the PC** (`install.sh`) takes the newest release from GitHub. It has no signature of its own: it
  trusts GitHub, as every `curl ... | bash` does. Read it first if you like; `--dry-run` goes through every step and
  runs none.
- **Plugins**, off unless you switch them on, come from the original project's list and are checked against its key.
- **Code of others** that is built in is listed in `tools/third-party.py`, which looks for newer versions every month.
