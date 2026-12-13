"""Build locally with the user's own Project Zohar installation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from render import assemble

here = Path(__file__).resolve().parent

def choose(value, label, default=None):
    if not value:
        value = input(label + (f" [{default}]" if default else "") + " > ").strip().strip('"') or default
    if not value:
        raise ValueError("Missing " + label)
    return Path(value).expanduser().resolve()

def build(argv=None, report=lambda message: None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("tools","us","jp","output"):
        parser.add_argument("--"+name)
    parser.add_argument("--original-audio", action="store_true")
    args = parser.parse_args(argv)
    tools = choose(args.tools,"Folder containing zmod.exe and zconv.exe")
    if tools.is_file():
        tools = tools.parent
    conv,mod = tools/"zconv.exe",tools/"zmod.exe"
    if not conv.is_file() or not mod.is_file():
        raise ValueError("Cannot find both Project Zohar tools")
    default = Path(os.environ.get("APPDATA","."))/"zohar/data/x1/main.zpk"
    sources = [choose(args.us,"US main.zpk or ISO",default),choose(args.jp,"Japanese ISO or main.zpk")]
    output = Path(args.output).resolve() if args.output else here/"Built"/"episode1-restoration.zpk"
    if output.exists():
        raise ValueError(f"{output} already exists. Move it before building again.")
    if output.suffix.lower() != ".zpk":
        raise ValueError("Output must end in .zpk")
    output.parent.mkdir(exist_ok=True,parents=True)
    checks = json.loads((here/"checks.json").read_text())
    def run(*cmd):
        with tempfile.TemporaryFile() as log:
            proc = subprocess.run(list(map(str,cmd)), stdout=log, stderr=log,
                                  stdin=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
            if proc.returncode:
                log.seek(max(0,log.tell()-800))
                raise ValueError(f"{cmd[1]} failed. " + log.read().decode("utf8","replace"))
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        root = Path(temp)
        tree = root/"mod"
        tree.mkdir()
        shutil.copyfile(here/"mod.toml",tree/"mod.toml")
        for idx,(region,source) in enumerate(zip(("us","jp"),sources)):
            report("Checking " + ("US" if idx==0 else "Japanese") + " game files")
            if source.is_dir():
                source = source/"main.zpk"
            if not source.is_file():
                raise ValueError(f"Missing input {source}")
            pack = source
            if source.suffix.lower() != ".zpk":
                report("Converting "+region.upper()+" disc. This can take several minutes.")
                run(conv,"identify",source)
                run(conv,"convert",source,root/(region+"-data"))
                pack = root/(region+"-data")/"main.zpk"
            if idx == 0:
                base = pack
            for key,hashes in checks.items():
                target = root/"source.bin"
                if key.endswith(".pss"):
                    run(mod,"extract",root/region,"--raw","--game","x1","--pack",pack,key)
                    target = root/region/"files"/key
                else:
                    run(conv,"entry",pack,str(Path(key)),target)
                with target.open("rb") as f:
                    digest = hashlib.file_digest(f,"sha256").hexdigest()
                if digest != hashes[idx]:
                    raise ValueError(f"Wrong or unsupported {region.upper()} edition at {key}")
                if idx and not key.endswith(".pss"):
                    dest = tree/"files"/key
                    dest.parent.mkdir(parents=True,exist_ok=True)
                    target.rename(dest)
                else:
                    target.unlink()

        report("Restoring footage and verifying English audio")
        assemble(root,args.original_audio)
        report("Packing and checking the mod")
        result = root/"episode1-restoration.zpk"
        run(mod,"pack",tree,result,"--game","x1")
        run(mod,"check",result,"--game","x1","--pack",base)
        result.rename(output)
    print("Ready:",output)

if __name__ == "__main__":
    try:
        build()
    except (OSError,ValueError,subprocess.CalledProcessError) as error:
        raise SystemExit(f"Build failed: {error}")

