"""run_lift.py KIT_SRC EXEFS WORK : ps5-kit's lifter (nx2/lift.py, unchanged) in one process, with _lift in place of the packages lz4,
numpy and capstone and of a64emit's shared library. main() is what the app calls. SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import sys
import types


def module(name, **names):
    m = types.ModuleType(name)
    m.__dict__.update(names)
    sys.modules[name] = m
    return m


def replace_packages():
    import _lift

    def nothing(*_, **__):
        raise RuntimeError("the lifter in the app runs in one process")
    block = module("lz4.block", decompress=lambda data, uncompressed_size: _lift.decompress(bytes(data), uncompressed_size))
    module("lz4", block=block)
    module("capstone")
    module("a64emit", UNHANDLED=1, TERMINATOR=2, translate=lambda items, batch=65536: _lift.translate(items), runtime_text=_lift.runtime_text)
    module("multiprocessing", get_context=nothing, get_all_start_methods=lambda: [])
    process = module("concurrent.futures.process", BrokenProcessPool=type("BrokenProcessPool", (RuntimeError,), {}))
    futures = module("concurrent.futures", ProcessPoolExecutor=nothing, process=process)
    module("concurrent", futures=futures)
    # adr_entries.fde_spans needs no numpy, so only that import is answered; the other function is replaced below.
    module("numpy")
    import adr_entries

    def code_address_refs(image_bin, meta, max_ahead=4, spans=None):
        texts = [(s["addr"], s["addr"] + s["size"]) for m in meta["modules"] for s in m["segments"] if s["name"] == ".text"]
        return set(_lift.code_addresses(image_bin, meta["base"], texts, spans or [], max_ahead))
    adr_entries.code_address_refs = code_address_refs


def main(kit_src, exefs, work, prepare=None):
    """prepare: called when the lifter's modules are there and before it runs"""
    nx2 = os.path.join(kit_src, "nx2")
    sys.path.insert(0, nx2)
    os.environ.update(OOT_WORK=work, LONGSHOT_LIFT_JOBS="1", LONGSHOT_LIFT_NO_FORK="1")
    replace_packages()
    import lift
    lift.coverage = lambda *_: None   # a report only
    if prepare:
        prepare()
    os.makedirs(os.path.join(work, "image"), exist_ok=True)
    sys.argv = [os.path.join(nx2, "lift.py"), "--standalone", "--write", "--exefs", exefs, "--work", work]
    lift.main()


if __name__ == "__main__":
    main(*sys.argv[1:4])
