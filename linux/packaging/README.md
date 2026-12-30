# Linux packages

| File | Use |
|---|---|
| `debian/` | Package recipe, shared by Ubuntu 26.04 and Debian 13 |
| `build_deb.sh` | Builds the `.deb` for the distribution it runs on |
| `test_deb.sh` | Installs a `.deb` on a bare system, uses it, removes it |
| `build_apt_repo.sh` | Turns a folder of `.deb` into a signed apt repository |
| `test_apt_repo.sh` | Installs NuxStellar from that repository on a bare system |

## Releasing

One tag releases both systems. **Never publish a Linux-only release as the
latest one**: the Windows updater follows the latest release and expects to
find an installer there.

1. Set the version in `CMakeLists.txt` and `vcpkg.json`, write the release notes
   in `docs/releases/`, commit, tag `vX.Y.Z`, push `main`, then the tag.
2. The `Build` workflow publishes the installer, the four `.deb` files and
   their checksums on GitHub.
3. Replace the generated text of the release with the notes:
   `gh release edit vX.Y.Z --notes-file docs/releases/X.Y.Z.md`.
4. The `Build` workflow also starts the `Apt repository` workflow, which rebuilds the repository
   from the packages of every release, tests it on both distributions and both
   architectures, and publishes it.

A tag with a suffix, such as `v1.2.0-beta1`, makes a pre-release and leaves the
apt repository alone.

To take a version back, delete its release and run `Apt repository` by hand.
Systems that already have it keep it until a higher version comes out.

## Setting up the repository (once)

1. In the settings of the GitHub repository, under Pages, choose *GitHub
   Actions* as the source and `apt.winstellar.fr` as the custom domain. In the
   DNS zone, point `apt.winstellar.fr` to `caelo-works.github.io` with a CNAME,
   not proxied by Cloudflare, so that GitHub can obtain the certificate.
2. Make sure the `github-pages` environment only accepts the `main` branch.
3. Create the signing key, and store it in that environment:

   ```bash
   export GNUPGHOME=$(mktemp -d)
   gpg --batch --passphrase '' --quick-gen-key 'NuxStellar packages <contact@caelo.works>' ed25519 sign never
   gpg --armor --export-secret-keys > nuxstellar-signing-key.asc
   gh secret set APT_SIGNING_KEY --env github-pages < nuxstellar-signing-key.asc
   ```

4. Move `nuxstellar-signing-key.asc` to offline storage. GitHub never shows a
   secret again, and without this key every user has to install a new one by
   hand. Whoever holds it can sign packages those systems will trust.
