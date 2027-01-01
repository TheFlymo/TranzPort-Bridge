# Public distribution privacy checklist

The current repository is private. Do not make it public until the existing
Git identities and the published test ZIP have been addressed. This plan is
not authorization to rewrite, force-push, publish, or change visibility.

## Prepare locally

- Set this checkout's `user.name` and `user.email` to the GitHub handle and
  the account's GitHub `noreply` address with `git config --local`. This
  changes future authors and committers only.
- Keep workstation settings, local notes, captures, logs, Finder metadata,
  and build output out of Git. Never include a real credential, personal
  mailmap, or a pre-rewrite backup in a release.
- Create a restricted local `git bundle --all` backup and record a SHA-256
  checksum and ref inventory. Verify it with `git bundle verify` and a local
  mirror clone. Store an offline copy on trusted storage before approving
  a rewrite. A Git bundle covers history and refs, not working-tree files,
  untracked files, or the actual GitHub release assets.
- Build and sign the app, then archive it without workstation ownership or
  timestamps:

  ```sh
  mkdir -p dist
  python3 tools/make-app-zip.py "build/package/TranzPort Bridge.app" \
    dist/TranzPort-Bridge-arm64.zip
  ```

  Verify the archive contains no owner fields or extended attributes and
  verify the app's signature after extracting it into a fresh directory.
  For a notarized build, also validate the stapled ticket after extraction.
  Keep the libusb license and corresponding source available alongside the
  download. The current ad hoc build remains for local testing.

## History rewrite plan — only after approval

1. **Freeze and inventory.** Coordinate a push freeze with collaborators.
   Record the exact current object IDs of all local and remote branches and
   tags to preserve, including the lightweight release tag and the annotated
   local checkpoints. Download the existing release assets to private
   storage if rollback of the GitHub release is needed. Confirm the verified
   backup still covers every ref about to be changed.
2. **Rewrite in an independent offline mirror.** Create a disposable mirror
   from the bundle. Keep an exact-match, private mailmap outside tracked
   files, mapping each identified personal author, committer, and annotated
   tagger identity to the approved noreply identity. Leave unrelated
   contributors untouched. Use `git-filter-repo`'s `--mailmap` with
   `--preserve-commit-hashes`, `--preserve-commit-encoding`,
   `--prune-empty never`, and `--prune-degenerate never`. The first flag
   preserves literal hash references in messages; the Git commit IDs still
   change. Keep commit trees, messages, parent topology, and dates, as well
   as tag names, dates, and messages. Rewriting a signed object would
   invalidate its signature; inventory signatures before proceeding.
3. **Verify before publishing.** Use the old-to-new commit map to compare
   each old and new tree ID, raw message, date, and ordered parent list.
   Check each branch and tag points to the intended rewritten object; inspect
   every author, committer, and tagger for missed personal identities.
   Re-run the privacy scan and automated tests. Retain the original bundle;
   do not send the old mirror, reflogs, or identity map to GitHub.
4. **Coordinate the remote update.** Confirm the remote refs still match the
   recorded IDs, then use explicit per-ref force-with-lease updates for the
   approved refs only. Keep local-only tags local unless separately approved.
   Confirm the GitHub release still targets the intended tag; replace the
   original ZIP and publish updated checksums alongside matching libusb
   source. Ask collaborators to re-clone rather than push from old clones.
5. **Re-audit while private.** Scan the reachable GitHub history, tags,
   release metadata, and downloaded assets before changing visibility. A
   rewrite cannot erase copies, old clones, or cached GitHub commit pages.
   If sensitive metadata remains accessible by an old SHA or cached page,
   address that with GitHub before making the repository public.
