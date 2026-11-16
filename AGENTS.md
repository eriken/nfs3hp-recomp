# Release completion

After releasing to GitHub:

- Wait for the GitHub build and release pipeline to succeed and verify that the expected download assets exist before reporting publication as complete.
- Prepare a local launcher for that exact released version, using its release package or a build from the released commit. Keep it in a version-specific directory under `outputs/` or `dist/` and verify its version and build ID.
- Automatically open that launcher after the pipeline succeeds. The user has authorized this as the default for every release; no additional confirmation is needed.
- Do not reveal the app in Finder or open Finder windows. Do not offer local file links as executable launch links; those opened a browser in this chat.
- Include the GitHub release link in the final reply and confirm that the matching launcher was opened.
