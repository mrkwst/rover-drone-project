"""Consistentiechecks voor de modulaire stapelmontage (#87).

Deze tests bewaken de afspraken uit issue #87:

- ``docs/mounting.md`` beschrijft de **drie niveaus** (0 Romi-basis,
  1 accupack, 2 carrier-module), de **quick-release** (uitlijnpinnen +
  thumbscrews) en de **accupack-borging** (borgstrip, cellen uitneembaar,
  XT30 uitneembaar).
- Het **connector-plan J1…Jn** noemt per connector het type en het aantal
  pinnen en is consistent met ``docs/wiring.md``.
- De nieuwe SVG ``docs/images/mounting_stack.svg`` is geldig, heeft geen
  externe resources en toont de stapel, J1…Jn en de borgstrip.
- ``CHANGELOG.md`` en de ``docs-check`` in CI kennen de nieuwe documentatie.

Draaien: python3 -m unittest discover -s docs/tests -p 'test_*.py'
"""

from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"
MOUNTING = DOCS / "mounting.md"
WIRING = DOCS / "wiring.md"
CHANGELOG = ROOT / "CHANGELOG.md"
CI = ROOT / ".github" / "workflows" / "ci.yml"
SVG = DOCS / "images" / "mounting_stack.svg"

# Ref -> (interface-fragment, connector-fragment, pinnen)
CONNECTOR_PLAN = {
    "J1": ("accu", "XT30", 2),
    "J2": ("schakelaar", "JST", 2),
    "J3": ("motoren", "JST", 4),
    "J4": ("encoders", "JST", 8),
    "J5": ("sonars", "JST", 8),
    "J6": ("TCRT5000", "JST", 12),
    "J7": ("noodstop", "JST", 2),
}


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def table_cells(line: str) -> list[str]:
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def connector_rows() -> dict[str, list[str]]:
    """Lees de J1…Jn-rijen uit de connector-plan-tabel in mounting.md."""
    rows: dict[str, list[str]] = {}
    for line in read(MOUNTING).splitlines():
        if not line.lstrip().startswith("|"):
            continue
        cells = table_cells(line)
        if not cells:
            continue
        ref = re.sub(r"[*`]", "", cells[0]).strip()
        if re.fullmatch(r"J\d+", ref):
            rows[ref] = cells
    return rows


class StackSectionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.text = read(MOUNTING)

    def test_stack_section_exists(self) -> None:
        self.assertRegex(
            self.text,
            re.compile(r"^##\s+\d+\.\s+Modulaire stapelmontage\b", re.MULTILINE),
            "mounting.md mist de sectie 'Modulaire stapelmontage'",
        )

    def test_three_levels_are_described(self) -> None:
        for level, keyword in (
            ("2", "carrier-module"),
            ("1", "accupack"),
            ("0", "Romi-basis"),
        ):
            self.assertRegex(
                self.text,
                rf"Niveau\s+\*{{0,2}}{level}\*{{0,2}}[^\n]*{re.escape(keyword)}",
                f"Niveau {level} ({keyword}) ontbreekt",
            )

    def test_quick_release_is_described(self) -> None:
        self.assertIn("uitlijnpin", self.text)
        self.assertIn("thumbscrew", self.text)
        self.assertIn("tool-less", self.text)
        self.assertIn("#13", self.text)
        self.assertRegex(self.text, r"[Kk]eyhole")

    def test_accupack_retention_is_described(self) -> None:
        self.assertIn("borgstrip", self.text)
        self.assertRegex(self.text, r"60\s*×\s*20\s*mm")
        self.assertIn("tray", self.text)
        self.assertRegex(self.text, r"[Cc]ellen blijven[^\n]*uitneembaar")
        self.assertRegex(self.text, r"XT30[^\n]*uitneembaar")
        self.assertIn("BMS", self.text)
        self.assertIn("schuim", self.text)

    def test_references_wiring_and_issues(self) -> None:
        self.assertIn("wiring.md", self.text)
        self.assertIn("#16", self.text)


class ConnectorPlanTests(unittest.TestCase):
    def setUp(self) -> None:
        self.text = read(MOUNTING)
        self.rows = connector_rows()
        self.wiring = read(WIRING)

    def test_all_connectors_present(self) -> None:
        self.assertEqual(set(self.rows), set(CONNECTOR_PLAN))

    def test_connector_types_and_pin_counts(self) -> None:
        for ref, (interface, connector, pins) in CONNECTOR_PLAN.items():
            with self.subTest(ref=ref):
                cells = self.rows[ref]
                self.assertGreaterEqual(len(cells), 4, f"{ref}: te weinig kolommen")
                self.assertIn(interface, cells[1], f"{ref}: interface wijkt af")
                self.assertIn(connector, cells[2], f"{ref}: connector wijkt af")
                self.assertEqual(
                    int(re.search(r"\d+", cells[3]).group(0)),
                    pins,
                    f"{ref}: aantal pinnen wijkt af",
                )

    def test_connector_plan_is_consistent_with_wiring(self) -> None:
        # wiring.md noemt de per-module JST-XH maten; het plan telt ze op.
        self.assertIn("JST-XH 4p", self.wiring)
        self.assertIn("JST-XH 3p", self.wiring)
        self.assertIn("XT30", self.wiring)
        self.assertIn("JST-XH", self.text)
        self.assertIn("XT30", self.text)
        # 2× 4p = 8p (encoders, sonars) en 4× 3p = 12p (TCRT).
        self.assertRegex(self.rows["J4"][2], r"2×\s*4")
        self.assertRegex(self.rows["J5"][2], r"2×\s*4")
        self.assertRegex(self.rows["J6"][2], r"4×\s*3")
        self.assertEqual(2 * 4, CONNECTOR_PLAN["J4"][2])
        self.assertEqual(2 * 4, CONNECTOR_PLAN["J5"][2])
        self.assertEqual(4 * 3, CONNECTOR_PLAN["J6"][2])

    def test_strain_relief_and_no_dupont_rule(self) -> None:
        self.assertRegex(self.text, r"[Tt]rekontlasting[^\n]*(board|châssis)")
        self.assertRegex(self.text, r"[Gg]een losse Dupont")


class SvgTests(unittest.TestCase):
    def setUp(self) -> None:
        self.text = read(SVG)
        self.root = ET.parse(SVG).getroot()

    def test_svg_is_valid_and_has_no_external_resources(self) -> None:
        for elem in self.root.iter():
            if local_name(elem.tag) in {"image", "script"}:
                self.fail(f"externe resource in SVG: <{local_name(elem.tag)}>")
            for name, value in elem.attrib.items():
                if local_name(name) == "href" and re.match(r"(https?:)?//", value):
                    self.fail(f"externe href in SVG: {value}")

    def test_svg_shows_stack_and_quick_release(self) -> None:
        for needle in ("Niveau 2", "Niveau 1", "Niveau 0", "standoff"):
            self.assertIn(needle, self.text, f"SVG mist {needle!r}")
        self.assertIn("uitlijnpin", self.text)
        self.assertIn("thumbscrew", self.text)

    def test_svg_shows_borgstrip(self) -> None:
        self.assertIn("borgstrip", self.text)
        self.assertIn("XT30", self.text)
        self.assertRegex(self.text, r"60\s*×\s*20\s*mm")

    def test_svg_shows_all_connectors(self) -> None:
        for ref in CONNECTOR_PLAN:
            self.assertIn(ref, self.text, f"SVG mist connector {ref}")


class DocumentationWiringTests(unittest.TestCase):
    def test_changelog_mentions_issue_87(self) -> None:
        text = read(CHANGELOG)
        self.assertIn("#87", text)
        self.assertIn("stapelmontage", text)

    def test_ci_docs_check_requires_new_svg(self) -> None:
        self.assertIn("docs/images/mounting_stack.svg", read(CI))


if __name__ == "__main__":
    unittest.main()
