"""Offline version install/select helpers; never mount, format, flash or deploy."""

from __future__ import annotations

import argparse
import logging
import os
import shutil
from pathlib import Path

from validate_dataset import require, validate_manifest

LOGGER = logging.getLogger(__name__)


def install(source: Path, rma_root: Path) -> Path:
    manifest, config = validate_manifest(source)
    require(manifest.package == "tf", "Only TF packages can be installed")
    destination = rma_root / "versions" / config.dataset_version
    require(
        not destination.exists(), "Version already exists; do not overwrite"
    )
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(source, destination)
    validate_manifest(destination)
    return destination


def select(
    rma_root: Path,
    version: str,
    web: Path,
    ecs_confirmed: bool,
    web_pending: bool = False,
) -> None:
    require(
        ecs_confirmed or web_pending,
        "Confirm same-version ECS availability or explicitly mark Web pending",
    )
    require(
        version
        and all(c.isascii() and (c.isalnum() or c in "-_") for c in version),
        "Invalid version identifier",
    )
    manifest, config = validate_manifest(rma_root / "versions" / version)
    require(config.dataset_version == version, "Directory/version mismatch")
    web_manifest, web_config = validate_manifest(web)
    require(
        manifest.package == "tf"
        and web_manifest.package == "web"
        and config == web_config
        and manifest.source_sha256 == web_manifest.source_sha256,
        "TF/Web version or source mismatch",
    )
    require(
        all(
            web_manifest.files.get(name) == entry
            for name, entry in manifest.files.items()
        ),
        "Web does not contain identical shared files",
    )
    pending = rma_root / "CURRENT.pending"
    # Exclusive creation refuses an interrupted previous selection; no blind overwrite.
    with pending.open("x", encoding="ascii", newline="\n") as stream:
        stream.write(version + "\n")
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(pending, rma_root / "CURRENT")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    copy = commands.add_parser("install")
    copy.add_argument("--source", type=Path, required=True)
    copy.add_argument("--rma-root", dest="rma_root", type=Path, required=True)
    choose = commands.add_parser("select")
    choose.add_argument("--rma-root", dest="rma_root", type=Path, required=True)
    choose.add_argument("--version", required=True)
    choose.add_argument("--web", type=Path, required=True)
    choose.add_argument("--ecs-confirmed", action="store_true")
    choose.add_argument("--web-pending", action="store_true")
    args = parser.parse_args()
    try:
        if args.command == "install":
            LOGGER.info(
                "Installed independently: %s",
                install(args.source, args.rma_root),
            )
        else:
            select(
                args.rma_root,
                args.version,
                args.web,
                args.ecs_confirmed,
                args.web_pending,
            )
            LOGGER.info(
                "Selected %s; verify at startup (FAT power-loss behavior needs hardware testing)",
                args.version,
            )
    except (OSError, ValueError, KeyError):
        LOGGER.exception(
            "Package operation failed; keep the previous verified version"
        )
        return 1
    return 0


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s"
    )
    raise SystemExit(main())
