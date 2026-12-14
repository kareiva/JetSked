# Building JetSked in Fedora COPR

The Fedora RPMs are built in the COPR project
[`kareiva/jetsked`](https://copr.fedorainfracloud.org/coprs/kareiva/jetsked/)
for Fedora 44, 45 and rawhide, on x86_64 and aarch64. Users install them with:

```sh
sudo dnf copr enable kareiva/jetsked
sudo dnf install jetsked
```

COPR builds from a release tag (`vX.Y.Z`) in this repository. It checks the tag
out and runs `.copr/Makefile`, which calls `packaging/rpm/make-srpm.sh` to make
the source RPM, then builds it in every chroot **without network**. COPR signs
the RPMs with its own project key; the GitHub release RPMs are signed with
`RPM-GPG-KEY-jetsked` instead.

**Automatic since the `COPR_CONFIG` secret exists:** pushing a final tag
`vX.Y.Z` runs `.github/workflows/release.yml`; once its Fedora RPM is built
and tested, the `copr` job points the COPR package at the tag and builds it
(steps 3 and 4 below), in parallel with the GitHub release. The job waits for
every chroot, so a failed COPR build shows as a failed job. Pre-releases are
not sent to COPR. Steps 3 and 4 are still the way to build by hand, for
example to retry.

The COPR API token in `COPR_CONFIG` expires 180 days after it was created.
When it does, the `copr` job fails with "renew the API token": get a new
config from <https://copr.fedorainfracloud.org/api/> and replace the secret
**[human]**.

Steps marked **[human]** need the maintainer's COPR login or push rights.

## 1. Prepare

1. On `master`, the tests pass (`ctest --test-dir build`) and the CI and lint
   workflows are green.
2. Optional, but it catches packaging problems before a tag exists: build the
   RPM locally in mock, which has no network either, like COPR.

   ```sh
   JETSKED_TAG=vX.Y.Z JETSKED_WORKTREE=1 packaging/rpm/make-srpm.sh /tmp/jetsked-srpm
   mock -r fedora-44-x86_64 --rebuild /tmp/jetsked-srpm/jetsked-X.Y.Z-1.*.src.rpm
   ```

   `JETSKED_WORKTREE=1` packs the working tree, including uncommitted changes,
   under the version given by `JETSKED_TAG`. Without it, the script builds
   exactly what the tag contains, which is what COPR does. The build takes
   about 15 minutes and must end with `100% tests passed`.

## 2. Tag **[human]**

```sh
git tag -a vX.Y.Z -m "JetSked X.Y.Z"
git push origin vX.Y.Z
```

The tag starts the GitHub release workflow, which also starts the COPR
build. A pre-release tag `vX.Y.Z-<id>` is not sent to COPR automatically;
built by hand, it becomes `Release: 0.1.<id>`, which sorts before the final
version, but anyone with the repository enabled would still receive it.

## 3. Point COPR at the tag (automatic; by hand **[human]**)

```sh
copr-cli edit-package-scm kareiva/jetsked \
  --name jetsked \
  --clone-url https://github.com/kareiva/JetSked.git \
  --commit vX.Y.Z \
  --spec packaging/rpm/jetsked.spec \
  --type git \
  --method make_srpm \
  --webhook-rebuild off
```

`edit-package-scm` needs every option again, not only `--commit`.

## 4. Build (automatic; by hand **[human]**)

```sh
copr-cli build-package kareiva/jetsked --name jetsked
```

copr-cli waits and prints each chroot's state. Builds are listed at
<https://copr.fedorainfracloud.org/coprs/kareiva/jetsked/builds/>. When a
chroot fails, open its `builder-live.log`. If the source RPM step fails with
"HEAD has no vX.Y.Z tag", the checkout has no tags; `make-srpm.sh` then needs
the tag passed as `JETSKED_TAG` from `.copr/Makefile`.

## 5. Verify

On a clean Fedora (no login needed):

```sh
for rel in 44 45; do
  podman run --rm registry.fedoraproject.org/fedora:$rel bash -euxc '
    dnf -y install dnf5-plugins
    dnf -y copr enable kareiva/jetsked
    dnf -y install jetsked
    rpm -qi jetsked | grep -E "^(Version|Release|Signature)"
    jetsked-cli --version
  '
done
```

Expect the tag's version and a signature from the COPR key.

## Rebuilding a version after a packaging fix

When only the packaging changed (spec, `.copr/`, `make-srpm.sh`), raise the
RPM Release instead of making a new version: build the commit with the fix
and set `JETSKED_RELEASE=2` (3, …) for `make-srpm.sh`, for example by
exporting it in `.copr/Makefile` for that build. Without a higher Release,
dnf does not offer the rebuilt package to people who already have the
version installed.
