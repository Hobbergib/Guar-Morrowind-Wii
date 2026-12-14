# GitHub basics for this project

A short guide to the parts of GitHub and git this project uses.

## Words you'll see

| Word | Meaning |
|---|---|
| **Repository (repo)** | The project: all its files and their full history. Ours is `Hobbergib/Guar-Morrowind-Wii` (it was `Hobbergib/TES3-Wii`, and `Hobbergib/Morrowind-Wii` before that; GitHub sends the old addresses to the new one); the folder on your PC is `~/Guar-Morrowind-Wii`. |
| **Commit** | One saved change, with a message saying what changed and why. |
| **Branch** | A separate line of commits. `main` is the official version; new work happens on other branches (like `claude/keen-hopper-91o7ot`) until it's ready. |
| **Pull request (PR)** | A request to merge a branch into `main`. It shows the changes, the test results, and the discussion. |
| **Merge** | Bringing a PR's commits into `main`. |
| **CI / Actions / checks** | GitHub builds and tests every push automatically. A green check means everything passed; a red X means something failed. |
| **Artifact** | A file produced by a CI run. Ours is `guar-hbc`, a ready-to-run build. |
| **Issue** | A bug report or idea, tracked on the repo's Issues tab. |
| **Clone / pull / push** | Copy the repo to your PC / download new commits / upload your commits. |

## How work flows here

1. Work is committed to a branch and pushed to GitHub.
2. A pull request shows the changes, and CI builds and tests them.
3. You test the build (see [testing.md](testing.md)) and look over the changes if you like.
4. When you're happy, you merge the pull request into `main`.

## Common tasks

**See what a pull request changes:** open it and click the **Files changed** tab. Green lines were added, red lines removed.

**See whether CI passed:** on the pull request, look near the bottom for "All checks have passed", or open the **Checks** tab. Click a failed check to see its log.

**Download a build without compiling:**
1. Open the **Actions** tab and click the latest green run.
2. Scroll to **Artifacts** and download `guar-hbc`.

**Merge a pull request:**
1. Check that CI is green and that you've tested the build.
2. On the pull request page, click **Merge pull request**, then **Confirm merge**.
3. GitHub offers to delete the branch afterwards. That's safe either way.
4. On your PC, switch to the updated `main`:

   ```sh
   git switch main
   git pull
   ```

**Comment on a change:** in **Files changed**, hover over a line and click the blue **+** to comment on that exact line. Use the box at the bottom of the **Conversation** tab for general comments.

**Report a bug or suggest an idea:** go to **Issues**, then **New issue**. Say what you did, what you expected, what happened, and include screenshots if you can.

**Undo a merge that broke something:** open the merged pull request and click **Revert**. That creates a new pull request that undoes it. Nothing on GitHub is lost for good, so experiment freely.

## Everyday git commands

| Command | What it does |
|---|---|
| `git status` | Shows which branch you're on and any files you've changed |
| `git switch <branch>` | Moves to another branch |
| `git pull` | Downloads the latest commits for the current branch |
| `git fetch` | Learns about new branches without changing your files |
| `git log --oneline -10` | Lists the last 10 commits |
| `git restore .` | Throws away your uncommitted changes to tracked files (careful) |

## Rules for this repo

- **Never commit Morrowind's files**: `.esm`, `.esp`, `.bsa`, meshes, textures, or anything converted from them. Keep them in your game folder or in `gamedata/`, which git ignores.
- Keep your GitHub password to yourself. git on the command line uses `gh auth login`, not your password.
