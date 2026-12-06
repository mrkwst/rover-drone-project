"""Consistentiechecks voor de modulaire stapelmontage (#87).

Deze tests bewaken de afspraken uit issue #87 en de fixronde op PR #88:

- ``docs/mounting.md`` beschrijft de **drie niveaus** (0 Romi-basis,
  1 accupack, 2 carrier-module), de **quick-release** (uitlijnpinnen +
  thumbscrews) en de **accupack-borging** (borgstrip, cellen uitneembaar,
  XT30 uitneembaar).
- Het **connector-plan** is expliciet begrensd: board-rand J1 + J3…J7,
  J2 = KCD1 op het châssis, board-interne netten gaan niet via J1…Jn.
- De **enige XT30** zit aan de pack-/châssiszijde tussen BMS en zekering;
  **J1 is de board-voedingsingang** en geen XT30.
- Het **hoogtebudget** (§11.6) is herleidbaar tot ≈32 mm, met ≈10 mm vrijloop.
- **GPIO0** (J7) draagt de strapping-waarschuwing.
- De nieuwe SVG ``docs/images/mounting_stack.svg`` is geldig, heeft geen
  externe resources en koppelt de connector-pinaantallen aan de doc-tabel.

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

# Board-rand: (interface-fragment, connector-fragment, pinnen).
BOARD_CONNECTORS = {
    "J1": ("voeding", "schroefklem", 2),
    "J3": ("motoren", "schroefklem", 4),
    "J4": ("encoders", "JST", 8),
    "J5": ("sonars", "JST", 8),
    "J6": ("TCRT5000", "JST", 12),
    "J7": ("noodstop", "JST", 2),
}
# Chassis-side; telt niet mee voor de board-rand.
CHASSIS_CONNECTORS = {
    "J2": ("KCD1", "KCD1", 2),
}
EXPECTED_BOARD_PIN_TOTAL = 36


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def table_cells(line: str) -> list[str]:
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def clean(cell: str) -> str:
    return re.sub(r"[*`]", "", cell).strip()


def section(text: str, start: str, end: str) -> str:
    """Tekst tussen twee markdown-koppen (exclusief de koppen)."""
    return text.split(start, 1)[1].split(end, 1)[0]


def first_mm(cell: str) -> int:
    match = re.search(r"(\d+)\s*mm", cell)
    if not match:
        raise AssertionError(f"geen mm-waarde in {cell!r}")
    return int(match.group(1))


def connector_rows() -> dict[str, list[str]]:
    """Lees de J-rijen uit het connector-plan in §11.4."""
    text = section(
        read(MOUNTING),
        "### 11.4 Connector-plan",
        "### 11.5 Montagevolgorde",
    )
    rows: dict[str, list[str]] = {}
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            continue
        cells = table_cells(line)
        if not cells:
            continue
        ref = clean(cells[0])
        if re.fullmatch(r"J\d+", ref):
            rows[ref] = cells
    return rows


def height_budget_rows() -> dict[str, int]:
    """Lees de hoogtebudget-tabel uit §11.6."""
    text = section(
        read(MOUNTING),
        "### 11.6 Hoogtebudget",
        "## 12. Zie ook",
    )
    rows: dict[str, int] = {}
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            continue
        cells = table_cells(line)
        if len(cells) < 2:
            continue
        label = clean(cells[0])
        if "→" in label and "mm" in cells[1]:
            rows[label] = first_mm(cells[1])
    return rows


def board_internal_rows() -> list[list[str]]:
    """Lees de board-interne netten-tabel uit §11.4."""
    text = section(
        read(MOUNTING),
        "#### Board-intern",
        "#### J-reeks",
    )
    rows: list[list[str]] = []
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            continue
        cells = table_cells(line)
        if len(cells) == 2 and clean(cells[0]) not in {"Net", "---"}:
            if set(clean(cells[0])) <= {"-"}:
                continue
            rows.append(cells)
    return rows


def svg_connector_pins() -> dict[str, int]:
    """Lees data-ref/data-pins uit de SVG-connectorgroepen."""
    root = ET.parse(SVG).getroot()
    pins: dict[str, int] = {}
    for elem in root.iter():
        ref = elem.attrib.get("data-ref")
        if ref:
            pins[ref] = int(elem.attrib["data-pins"])
    return pins


def local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


class StackSectionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.text = read(MOUNTING)

    def test_stack_section_exists(self) -> None:
        self.assertRegex(
            self.text,
            re.compile(r"^##\s+\d+\.\s+Modulaire stapelmontage\b", re.MULTILINE),
            "mounting.md mist de sectie 'Modulaire stapelmontage'",
        )

    def test_three_levels_table(self) -> None:
        for level, keyword in (
            ("2", "carrier-module"),
            ("1", "accupack"),
            ("0", "Romi-basis"),
        ):
            self.assertRegex(
                self.text,
                rf"\|\s*\*\*Niveau\s+{level}\*\*[^\n]*{re.escape(keyword)}",
                f"Niveau {level} ({keyword}) ontbreekt in de niveautabel",
            )
        self.assertRegex(self.text, r"encoders op de achteras")
        self.assertNotIn("kont-assen", self.text)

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

    def test_height_budget_is_derivable(self) -> None:
        rows = height_budget_rows()
        encoder_to_deck = rows["Encoder-as → bovenkant Romi-chassis (dek)"]
        deck_to_pack = rows["Chassis/dek → pack-top"]
        pack_to_board = rows["Pack-top → board-onderkant (vrijloop)"]
        total = rows["Board-onderkant → encoder-as (totaal)"]
        self.assertEqual(encoder_to_deck, 0)
        self.assertEqual(deck_to_pack, 22)
        self.assertEqual(pack_to_board, 10)
        self.assertEqual(total, encoder_to_deck + deck_to_pack + pack_to_board)
        self.assertGreaterEqual(total, 25)
        self.assertLessEqual(total, 35)
        self.assertIn("meet na", self.text.lower())

    def test_references_wiring_and_issues(self) -> None:
        self.assertIn("wiring.md", self.text)
        self.assertIn("#16", self.text)


class ConnectorPlanTests(unittest.TestCase):
    def setUp(self) -> None:
        self.text = read(MOUNTING)
        self.rows = connector_rows()
        self.wiring = read(WIRING)

    def test_connector_table_matches_expected(self) -> None:
        expected = {**BOARD_CONNECTORS, **CHASSIS_CONNECTORS}
        self.assertEqual(set(self.rows), set(expected))
        for ref, (interface, connector, pins) in expected.items():
            with self.subTest(ref=ref):
                cells = self.rows[ref]
                self.assertGreaterEqual(len(cells), 6, f"{ref}: te weinig kolommen")
                self.assertIn(interface.lower(), cells[2].lower(), f"{ref}: interface wijkt af")
                self.assertIn(connector.lower(), cells[3].lower(), f"{ref}: connector wijkt af")
                self.assertEqual(
                    first_mm(cells[4] + " mm"),
                    pins,
                    f"{ref}: aantal pinnen wijkt af",
                )

    def test_j2_is_chassis_side_and_excluded_from_total(self) -> None:
        self.assertIn("chassis", self.rows["J2"][1].lower())
        board_rows = {
            ref: cells
            for ref, cells in self.rows.items()
            if "board-rand" in cells[1].lower()
        }
        self.assertEqual(set(board_rows), set(BOARD_CONNECTORS))
        total = sum(first_mm(cells[4] + " mm") for cells in board_rows.values())
        self.assertEqual(total, EXPECTED_BOARD_PIN_TOTAL)
        self.assertIn("36 pinnen", self.text)
        self.assertRegex(self.text, r"J2[^\n]*telt niet mee")

    def test_j1_is_board_input_not_xt30(self) -> None:
        self.assertNotIn("XT30", self.rows["J1"][3])
        self.assertIn("J1 is de board-voedingsingang, geen XT30", self.text)
        self.assertRegex(self.text, re.compile(r"enige XT30.{0,160}boxwand", re.DOTALL))
        self.assertRegex(self.text, r"tussen\s+BMS\s+en\s+zekering")

    def test_cable_gap_wires_follow_from_j1(self) -> None:
        self.assertIn("Welke draden de kabel-gap oversteken", self.text)
        self.assertRegex(self.text, re.compile(r"geschakelde `P\+`.{0,140}`P−`", re.DOTALL))
        self.assertRegex(self.text, re.compile(r"J1 pen 1.{0,120}J1 pen 2", re.DOTALL))

    def test_board_internal_nets_are_not_connectors(self) -> None:
        rows = board_internal_rows()
        self.assertTrue(rows, "board-interne netten-tabel ontbreekt")
        for net, where in rows:
            self.assertIn("op het board", where.lower(), f"{net}: niet als board-intern gemarkeerd")
        joined = " ".join(net for net, _ in rows)
        for needle in ("P+", "P−", "sterpunt", "Buck", "TB6612", "200k/10k", "GPIO33", "3V3"):
            self.assertIn(needle, joined, f"board-intern net ontbreekt: {needle}")

    def test_j4_j5_are_5v_and_j6_has_no_divider(self) -> None:
        self.assertIn("5 V", self.rows["J4"][5])
        self.assertIn("5 V", self.rows["J5"][5])
        self.assertRegex(self.text, re.compile(r"delers.{0,160}op het board", re.DOTALL))
        self.assertIn("geen deler", self.text.lower())

    def test_j7_gpio0_strapping_warning(self) -> None:
        self.assertIn("strapping-pin", self.text)
        self.assertRegex(self.text, re.compile(r"GPIO0.{0,80}opstarten.{0,80}laag", re.DOTALL))
        self.assertRegex(self.text, r"download-modus")
        self.assertRegex(self.text, r"NO-contact|in rust open")

    def test_wiring_consistency(self) -> None:
        self.assertIn("JST-XH 4p", self.wiring)
        self.assertIn("JST-XH 3p", self.wiring)
        self.assertIn("XT30", self.wiring)
        self.assertIn("J1", self.wiring)
        self.assertRegex(self.wiring, r"XT30 pen 1")
        self.assertRegex(self.wiring, r"XT30 pen 2")

    def test_strain_relief_and_no_dupont_rule(self) -> None:
        self.assertRegex(self.text, r"[Tt]rekontlasting[^\n]*(board|châssis)")
        self.assertRegex(self.text, r"[Gg]een losse\s+Dupont")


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
        self.assertNotIn("kont-assen", self.text)

    def test_svg_shows_borgstrip(self) -> None:
        self.assertIn("borgstrip", self.text)
        self.assertIn("XT30", self.text)
        self.assertRegex(self.text, r"60\s*×\s*20\s*mm")

    def test_svg_connector_pins_match_doc_table(self) -> None:
        expected = {ref: pins for ref, (_, _, pins) in BOARD_CONNECTORS.items()}
        self.assertEqual(svg_connector_pins(), expected)
        self.assertNotIn("J2", svg_connector_pins())

    def test_svg_mentions_chassis_j2(self) -> None:
        self.assertIn("J2", self.text)
        self.assertIn("KCD1", self.text)
        self.assertRegex(self.text, r"J2[^\n]*chassis|chassis[^\n]*J2")
        self.assertRegex(self.text, r"36 pinnen")


class DocumentationWiringTests(unittest.TestCase):
    def test_changelog_mentions_issue_87(self) -> None:
        text = read(CHANGELOG)
        self.assertIn("#87", text)
        self.assertIn("stapelmontage", text)
        self.assertIn("36 pinnen", text)
        self.assertNotIn("kont-assen", text)

    def test_ci_docs_check_requires_new_svg(self) -> None:
        self.assertIn("docs/images/mounting_stack.svg", read(CI))


if __name__ == "__main__":
    unittest.main()
