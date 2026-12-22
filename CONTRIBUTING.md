# Contributing to Prism

Thanks for taking the time to help. This is a short guide to the process. The engineering rules,
design decisions and gotchas live in **[AGENTS.md](AGENTS.md)**. Read it before writing code,
whether you are a person or a coding agent.

## Before you start

- For anything larger than a bug fix, open an issue first so the approach can be agreed on before
  you write the code. A rejected PR is a waste of your evening, not just ours.
- Blank issues are disabled. Use one of the [issue templates](.github/ISSUE_TEMPLATE).
- What is planned is on the
  [Prism Roadmap](https://github.com/orgs/CutWire-Studios/projects/3).
- One logical change per pull request. Unrelated fixes belong in their own PR.

## Building and testing

Dependencies and platform notes are in the [README](README.md#building). Presets and test commands
are in [AGENTS.md](AGENTS.md#build-and-test).

## Pull requests

- The rules, code style and [commit style](AGENTS.md#commits) in AGENTS.md apply to every PR.
- The full test suite must pass. If a test is already broken on `main`, say so in the PR rather
  than working around it.
- Say which platforms you tested on. Capture, audio and GPU code behaves differently on each.
- Translations: see [docs/i18n.md](docs/i18n.md).

## Use of AI

AI-assisted work is welcome, within limits. The point of these rules is that a human is
accountable for everything that lands in the repository.

**Allowed:**

- Submitting AI-generated or AI-assisted code.

**Prohibited:**

- Automating commits or pull requests with AI. A human must drive the submission.
- Writing commit messages with AI.
- Using AI to open issues, discussions, or comments.

**Required:** any AI-generated code must be reviewed by you *before* it is committed. You are
submitting it as your own work, and you are expected to be able to explain and defend every line of
it in review.

Note that AI-generated commit messages are typically accompanied by a `Co-Authored-By` trailer for
the AI tool. That trailer is a sign the rules above were not followed, so remove such trailers and
write the message yourself.

## Licence

Prism is GPL-3.0. By contributing, you agree that your contributions are licensed under the same
terms. Do not submit code you do not have the right to relicense, including code copied from
projects under an incompatible licence.
