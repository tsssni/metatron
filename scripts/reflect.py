import argparse
import re
from pathlib import Path

from clang import cindex as ci

K, A = ci.CursorKind, ci.AccessSpecifier


def has_attr(c: ci.Cursor, raw: str) -> bool:
    s = c.extent.start.offset
    pre = re.split(r"[;{}]", raw[max(0, s - 256) : s])[-1]
    return "mtt::reflection" in pre + raw[s : c.extent.end.offset].split("(", 1)[0]


def ns_type(node: ci.Cursor) -> tuple[str, str, str]:
    ns, ty, cur = [], [node.spelling], node.semantic_parent
    while cur and cur.kind != K.TRANSLATION_UNIT:
        if cur.kind == K.NAMESPACE and cur.spelling:
            ns.append(cur.spelling)
        elif cur.kind in (K.STRUCT_DECL, K.CLASS_DECL):
            ty.append(cur.spelling)
        cur = cur.semantic_parent
    ns_s, ty_s = "::".join(reversed(ns)), "::".join(reversed(ty))
    return ns_s, ty_s, f"{ns_s}::{ty_s}" if ns_s else ty_s


def extract_field(c: ci.Cursor, raw: str) -> tuple[str, str, str | None]:
    snip = raw[c.extent.start.offset : c.extent.end.offset].strip()
    default = None
    if "=" in snip:
        default = snip.split("=", 1)[1].strip()
    elif m := re.search(rf"\b{re.escape(c.spelling)}\s*(\{{.*\}})$", snip, re.DOTALL):
        default = m.group(1)
    return c.type.spelling, c.spelling, default


def extract_fields(c: ci.Cursor, raw: str) -> list[tuple[str, str, str | None]]:
    first = None
    for ch in c.get_children():
        if ch.access_specifier != A.PUBLIC or ch.kind != K.CONSTRUCTOR:
            continue
        if ch.is_copy_constructor() or ch.is_move_constructor():
            continue
        params = [extract_field(p, raw) for p in ch.get_arguments() if p.spelling]
        if has_attr(ch, raw):
            return params
        if first is None or (not first and params):
            first = params
    if first is not None:
        return first
    return [extract_field(ch, raw) for ch in c.get_children() if ch.kind == K.FIELD_DECL and ch.access_specifier == A.PUBLIC]


def iter_headers(dirs: list[Path]):
    seen: set[Path] = set()
    for d in dirs:
        for p in sorted([*d.rglob("*.hpp"), *d.rglob("*.h")]) if d.is_dir() else ():
            if p not in seen:
                seen.add(p)
                yield d, p


def fmt_type(fty: str) -> str:
    fty = re.sub(r"\bconst\s+([^&*]+?)\s*([&*]+)", r"\1 const\2", fty)
    return re.sub(r"\s+([&*]+)", r"\1", fty)


def generate_cpp(ns: str, ty: str, name: str, hdr: str, target: str, fields) -> str:
    descs, exts, deps, args = [], [], [], []
    for rawty, fn, default in fields:
        fty = fmt_type(rawty)
        if "Scene::View<" in fty:
            deps.append(fty)
            args.append(f"{fty.replace('const', '').replace('&', '').strip()}{{&scene}}")
        elif default and re.search(r"\bext\s*<", default):
            m = re.search(r'ext\s*<.*,\s*"([^"]+)"\s*>', default)
            en = m.group(1) if m else fn
            exts.append(f'"{en}"')
            args.append(f'mtt::scene::Scene::extract<{fty.replace("&", "").strip()}>(ext, "{en}")')
        else:
            deps.append(fty)
            init = f" = mtt::scene::translate<{fty}>({default})" if default else "{}"
            descs.append(f"    mtt::scene::field<{fty}> {fn}{init};")
            args.append(f"mtt::scene::resolve<{fty}>(scene, desc.{fn})")

    dname = f"{ty.replace('::', '_')}_Desc"
    dblk = f"\nstruct {dname} final {{\n" + "\n".join(descs) + "\n};\n" if descs else ""
    lblk = f"    auto desc = {dname}{{}};\n    mtt::core::json::load(json, desc);\n" if descs else ""
    ns_o, ns_c = (f"namespace {ns} {{\n", "\n}") if ns else ("", "")
    incs = "\n".join(f"#include <{h}>" for h in sorted({hdr, "metatron/scene/scene.hpp"}))
    init_ts = ", ".join([target, *deps])
    call_args = ", ".join(["entity", *args])
    jp, ep = (" json" if descs else ""), (" ext" if exts else "")

    return (
        f"// Auto-generated reflection for {name} — DO NOT EDIT\n"
        f"{incs}\n\n"
        f"{ns_o}{dblk}\nnamespace {{\n\n"
        f'auto const _reg = mtt::scene::Scene::init<{init_ts}>("{name}", {{{", ".join(exts)}}}, [](mtt::scene::Scene& scene, std::string_view entity, std::string_view{jp}, mtt::scene::Scene::External_Map const&{ep}) {{\n'
        f"{lblk}    scene.construct<{target}, {name}>({call_args});\n}});\n\n"
        f"}}{ns_c}\n"
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scan-dirs", nargs="+")
    ap.add_argument("--include-dirs", nargs="+", required=True)
    ap.add_argument("--output-dir", required=True)
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()

    inc = [Path(d).resolve() for d in args.include_dirs]
    scans = [Path(d).resolve() for d in args.scan_dirs] if args.scan_dirs else inc
    out = Path(args.output_dir)

    targets, includes = {}, []
    for d, p in iter_headers(scans):
        raw = p.read_text(encoding="utf-8", errors="ignore")
        if "mtt::reflection" in raw:
            r = p.resolve()
            targets[r] = (raw, str(p.relative_to(d)))
            includes.append(f'#include "{r}"')

    if args.list:
        names = set()
        for raw, _ in targets.values():
            m = re.search(r"namespace\s+([A-Za-z0-9_:]+)\s*\{", raw)
            ns = f"{m.group(1)}::" if m else ""
            for tm in re.finditer(r"struct\s+\[\[mtt::reflection\]\]\s+([A-Za-z_]\w*)", raw):
                names.add(f"{ns}{tm.group(1)}".lower().replace("::", "_"))
        print(";".join(str(out / f"{n}.gen.cpp") for n in sorted(names)), end="")
        return

    if not includes:
        return
    cargs = ["-x", "c++", "-std=c++23", *(f"-I{d}" for d in inc), "-Wno-unknown-attributes"]
    tu = ci.Index.create().parse("__reflect_umbrella__.cpp", args=cargs, unsaved_files=[("__reflect_umbrella__.cpp", "\n".join(includes) + "\n")], options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES)
    out.mkdir(parents=True, exist_ok=True)
    cache: dict[str, tuple[str, str] | None] = {}

    def visit(node: ci.Cursor) -> None:
        if node.location.file:
            fn = node.location.file.name
            if fn not in cache:
                cache[fn] = targets.get(Path(fn).resolve())
            if (entry := cache[fn]) is None:
                return
            raw, hdr = entry
            if node.kind == K.STRUCT_DECL and node.is_definition():
                head = raw[node.extent.start.offset : node.extent.end.offset].split("{", 1)[0]
                if "mtt::reflection" in head:
                    ns, ty, name = ns_type(node)
                    alias = next((ch.result_type.get_canonical().spelling for ch in node.get_children() if ch.kind == K.CONVERSION_FUNCTION and ch.access_specifier == A.PUBLIC and has_attr(ch, raw)), name)
                    dst = out / f"{name.lower().replace('::', '_')}.gen.cpp"
                    content = generate_cpp(ns, ty, name, hdr, alias, extract_fields(node, raw))
                    if not dst.exists() or dst.read_text(encoding="utf-8") != content:
                        dst.write_text(content, encoding="utf-8")
                    return
        for ch in node.get_children():
            visit(ch)

    visit(tu.cursor)


if __name__ == "__main__":
    main()
