"""Consistentiechecks voor het montageplan en de pin-layouts (#85).

Deze tests bewaken de afspraken uit issue #85:
- ESP32 2x15, TB6612 2x8, MPU 1x8 en buck 8 pinnen (2 per hoek) = 62 on-board.
- TCRT5000 is een 3-pins digitale module op 3V3; de firmware leest de pin via
  de ADC (0/~4095), binair bruikbaar (#18).
- De pin-tabellen in de docs komen overeen met ``firmware/src/pinout.h``.
- De SVG is geldig, heeft de juiste socket-footprints en geen externe resources.

Draaien: python3 -m unittest discover -s docs/tests -p 'test_*.py'
"""

from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"
PINOUT_H = ROOT / "firmware" / "src" / "pinout.h"

# Secties die expliciet als historisch zijn gemarkeerd, vallen buiten de
# restanten-scan. Zo blijft oude meetdata bewaard zonder de huidige docs te
# vervuilen.
HIST_START = "<!-- docs-test:historisch:start -->"
HIST_END = "<!-- docs-test:historisch:end -->"

PIN_DEFINE_RE = re.compile(
    r"^\s*#define\s+(PIN_[A-Z0-9_]+)\s+(\d+)\b", re.MULTILINE
)


def read_doc(name: str) -> str:
    return (DOCS / name).read_text(encoding="utf-8")


def all_docs() -> list[Path]:
    return sorted(DOCS.glob("*.md"))


def strip_historical(text: str) -> str:
    """Verwijder expliciet historische blokken vóór de restanten-scan."""
    lines: list[str] = []
    in_history = False
    for line in text.splitlines():
        if HIST_START in line:
            in_history = True
            continue
        if HIST_END in line:
            in_history = False
            continue
        if not in_history:
            lines.append(line)
    return "\n".join(lines)


def local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def firmware_pins() -> dict[str, int]:
    text = PINOUT_H.read_text(encoding="utf-8")
    pins = {m.group(1): int(m.group(2)) for m in PIN_DEFINE_RE.finditer(text)}
    if not pins:
        raise AssertionError("geen PIN_*-defines gevonden in pinout.h")
    return pins


def table_cells(line: str) -> list[str]:
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def split_section(text: str, start: str, end: str) -> str:
    return text.split(start, 1)[1].split(end, 1)[0]


# Signaal -> macro, voor de mensleesbare pin-tabellen.
WIRING_LABELS = {
    "STBY": "PIN_MOTOR_STBY",
    "AIN1": "PIN_MOTOR_AIN1",
    "AIN2": "PIN_MOTOR_AIN2",
    "PWMA": "PIN_MOTOR_PWMA",
    "BIN1": "PIN_MOTOR_BIN1",
    "BIN2": "PIN_MOTOR_BIN2",
    "PWMB": "PIN_MOTOR_PWMB",
    "Enc LA": "PIN_ENC_LA",
    "Enc LB": "PIN_ENC_LB",
    "Enc RA": "PIN_ENC_RA",
    "Enc RB": "PIN_ENC_RB",
    "US Front Trig": "PIN_US_FRONT_TRIG",
    "US Front Echo": "PIN_US_FRONT_ECHO",
    "US Rear Trig": "PIN_US_REAR_TRIG",
    "US Rear Echo": "PIN_US_REAR_ECHO",
    "SDA": "PIN_I2C_SDA",
    "SCL": "PIN_I2C_SCL",
    "Line L2 (linksbuiten)": "PIN_LINE_L2",
    "Line L1 (linksbinnen)": "PIN_LINE_L1",
    "Line R1 (rechtsbinnen)": "PIN_LINE_R1",
    "Line R2 (rechtsbuiten)": "PIN_LINE_R2",
    "Bat Voltage": "PIN_BAT_VOLTAGE",
    "Emergency Stop": "PIN_EMERGENCY_STOP",
    "Buzzer": "PIN_BUZZER",
}

REFERENCE_LABELS = {
    "STBY": "PIN_MOTOR_STBY",
    "AIN1": "PIN_MOTOR_AIN1",
    "AIN2": "PIN_MOTOR_AIN2",
    "PWMA": "PIN_MOTOR_PWMA",
    "BIN1": "PIN_MOTOR_BIN1",
    "BIN2": "PIN_MOTOR_BIN2",
    "PWMB": "PIN_MOTOR_PWMB",
    "Enc LA": "PIN_ENC_LA",
    "Enc LB": "PIN_ENC_LB",
    "Enc RA": "PIN_ENC_RA",
    "Enc RB": "PIN_ENC_RB",
    "US Front Trig": "PIN_US_FRONT_TRIG",
    "US Front Echo": "PIN_US_FRONT_ECHO",
    "US Rear Trig": "PIN_US_REAR_TRIG",
    "US Rear Echo": "PIN_US_REAR_ECHO",
    "SDA": "PIN_I2C_SDA",
    "SCL": "PIN_I2C_SCL",
    "Line L2 (linksbuiten)": "PIN_LINE_L2",
    "Line L1 (linksbinnen)": "PIN_LINE_L1",
    "Line R1 (rechtsbinnen)": "PIN_LINE_R1",
    "Line R2 (rechtsbuiten)": "PIN_LINE_R2",
    "Bat Voltage": "PIN_BAT_VOLTAGE",
    "Emergency Stop": "PIN_EMERGENCY_STOP",
    "Buzzer": "PIN_BUZZER",
}


class FirmwarePinTableTests(unittest.TestCase):
    """De docs moeten exact dezelfde GPIO's noemen als pinout.h."""

    def setUp(self) -> None:
        self.pins = firmware_pins()

    def test_mounting_macro_table_matches_pinout_h(self) -> None:
        text = read_doc("mounting.md")
        doc_pins: dict[str, int] = {}
        for line in text.splitlines():
            match = re.search(r"`(PIN_[A-Z0-9_]+)`", line)
            if not match:
                continue
            cells = table_cells(line)
            numbers = re.findall(r"\d+", cells[-1]) if cells else []
            self.assertEqual(
                len(numbers),
                1,
                f"onduidelijke GPIO-waarde voor {match.group(1)}: {line}",
            )
            doc_pins[match.group(1)] = int(numbers[0])

        self.assertEqual(
            set(doc_pins),
            set(self.pins),
            "mounting.md §5.1 moet alle PIN_*-macro's uit pinout.h noemen",
        )
        for macro, gpio in self.pins.items():
            self.assertEqual(doc_pins[macro], gpio, f"{macro} wijkt af")

    def test_wiring_pin_table_matches_pinout_h(self) -> None:
        text = read_doc("wiring.md")
        found: dict[str, int] = {}
        for line in text.splitlines():
            if not line.lstrip().startswith("|"):
                continue
            cells = table_cells(line)
            if len(cells) < 3:
                continue
            label = re.sub(r"[*`~]", "", cells[0]).strip()
            macro = WIRING_LABELS.get(label)
            if not macro:
                continue
            match = re.search(r"GPIO\s*(\d+)", cells[2])
            self.assertIsNotNone(
                match, f"geen GPIO in de rij van {label!r}: {line}"
            )
            found[macro] = int(match.group(1))

        self.assertEqual(
            set(found),
            set(self.pins),
            "wiring.md pin-tabel moet alle PIN_*-macro's dekken",
        )
        for macro, gpio in self.pins.items():
            self.assertEqual(found[macro], gpio, f"{macro} wijkt af in wiring.md")

    def test_pinout_reference_labels_match_pinout_h(self) -> None:
        text = read_doc("pinout_reference.md")
        found: dict[str, int] = {}
        for label, macro in REFERENCE_LABELS.items():
            match = re.search(
                re.escape(label) + r"\s*→\s*GPIO\s*(\d+)", text
            )
            self.assertIsNotNone(
                match, f"{label!r} ontbreekt in pinout_reference.md"
            )
            found[macro] = int(match.group(1))

        self.assertEqual(
            set(found),
            set(self.pins),
            "pinout_reference.md moet alle PIN_*-macro's dekken",
        )
        for macro, gpio in self.pins.items():
            self.assertEqual(
                found[macro], gpio, f"{macro} wijkt af in pinout_reference.md"
            )


class MountingPinLayoutTests(unittest.TestCase):
    def setUp(self) -> None:
        self.mounting = read_doc("mounting.md")

    def _onboard_rows(self) -> dict[str, list[str]]:
        section = split_section(
            self.mounting, "#### On-board sockets", "**Totaal on-board"
        )
        rows: dict[str, list[str]] = {}
        for line in section.splitlines():
            if not line.lstrip().startswith("|"):
                continue
            cells = table_cells(line)
            if len(cells) < 2:
                continue
            module = re.sub(r"[*`]", "", cells[0]).strip()
            if not module or module.startswith("---") or module == "Module":
                continue
            rows[module] = cells
        return rows

    @staticmethod
    def _pin_count(cell: str) -> int:
        if "2 per hoek" in cell:
            return 8
        match = re.search(
            r"(\d+)\s*[×x]\s*(\d+)(?:\s*=\s*\*{0,2}(\d+))?", cell
        )
        if not match:
            raise AssertionError(f"geen pin-aantal in {cell!r}")
        first = int(match.group(1))
        second = int(match.group(2))
        total = int(match.group(3)) if match.group(3) else first * second
        if first * second != total:
            raise AssertionError(f"pin-rekensom klopt niet in {cell!r}")
        return total

    def test_onboard_socket_counts_are_62(self) -> None:
        rows = self._onboard_rows()
        counts = {module: self._pin_count(cells[1]) for module, cells in rows.items()}
        self.assertEqual(
            counts,
            {
                "ESP32 DevKitC V1": 30,
                "TB6612FNG": 16,
                "MPU-6050 (GY-521)": 8,
                "MP1584 buck": 8,
            },
        )
        self.assertEqual(sum(counts.values()), 62)
        self.assertRegex(self.mounting, r"30\s*\+\s*16\s*\+\s*8\s*\+\s*8\s*=\s*62")
        self.assertRegex(self.mounting, r"[Tt]wee strips van 40")

    def test_tb6612_uses_2x8_and_motor_pads(self) -> None:
        cells = self._onboard_rows()["TB6612FNG"]
        tb6612 = " ".join(cells)
        self.assertEqual(self._pin_count(cells[1]), 16)
        self.assertIn("2× 8", tb6612)
        self.assertIn("VM", tb6612)
        self.assertIn("2-pins klem", tb6612)
        self.assertIn("AO1/AO2/BO1/BO2", tb6612)
        self.assertIn("module opgedrukt", tb6612)

    def test_buck_has_eight_pins_and_four_nets(self) -> None:
        cells = self._onboard_rows()["MP1584 buck"]
        buck = " ".join(cells)
        self.assertEqual(self._pin_count(cells[1]), 8)
        self.assertIn("2 per hoek", buck)
        self.assertIn("4× 2-pins", buck)
        for net in ("IN+", "IN−", "OUT+", "OUT−"):
            self.assertIn(net, buck)

    def test_tcrt_is_digital_three_pin_and_direct(self) -> None:
        section = split_section(
            self.mounting, "#### Off-board aansluitingen", "#### Strips en aantallen"
        )
        tcrt = next(
            line for line in section.splitlines() if "TCRT5000" in line and "|" in line
        )
        cells = table_cells(tcrt)
        self.assertEqual(self._pin_count(cells[1]), 3)
        self.assertIn("JST-XH 3p", cells[2])
        row = " ".join(cells)
        self.assertIn("3-pins digitaal", row)
        self.assertIn("geen deler", row)
        self.assertIn("binair", row)
        self.assertIn("34/35/36/39", row)


class DocsRemnantTests(unittest.TestCase):
    """Geen oude aannames meer buiten expliciet historische blokken."""

    def test_no_old_socket_or_tcrt_remnants(self) -> None:
        forbidden = [
            (re.compile(r"2\s*[×x]\s*6\b"), "oude TB6612-indeling 2×6"),
            (re.compile(r"\b54\s*pinnen\b", re.IGNORECASE), "oud socket-totaal 54"),
            (re.compile(r"\banalo(og|ge)\b", re.IGNORECASE), "analoog/analoge"),
        ]
        for path in all_docs():
            text = strip_historical(path.read_text(encoding="utf-8"))
            for lineno, line in enumerate(text.splitlines(), start=1):
                if "(historisch)" in line.lower():
                    continue
                for pattern, label in forbidden:
                    self.assertIsNone(
                        pattern.search(line),
                        f"{path.name}:{lineno}: restant {label}: {line.strip()}",
                    )
                if re.search(r"1\s*[×x]\s*4", line) and re.search(
                    r"tcrt|lijnsensor", line, re.IGNORECASE
                ):
                    self.fail(
                        f"{path.name}:{lineno}: 1×4 in TCRT-context: {line.strip()}"
                    )


class OtherDocsConsistencyTests(unittest.TestCase):
    def test_wiring_describes_tcrt_as_three_pin_digital(self) -> None:
        text = read_doc("wiring.md")
        self.assertIn("3-pins digitaal", text)
        self.assertIn("analogRead", text)
        self.assertIn("#18", text)
        self.assertIn("34/35/36/39", text)

    def test_pinout_reference_describes_adc_read_as_binary(self) -> None:
        text = read_doc("pinout_reference.md")
        self.assertIn("1×3 digitaal", text)
        self.assertIn("ADC (0/≈4095)", text)
        self.assertIn("binair bruikbaar", text)

    def test_bom_notes_module_print_as_source_of_truth(self) -> None:
        text = read_doc("bom.md")
        self.assertIn("62 pinnen", text)
        self.assertIn("2×8", text)
        self.assertIn("2 per hoek", text)
        self.assertIn("1×3", text)
        self.assertIn("moduleopdruk", text)

    def test_bom_cheap_uses_digital_tcrt(self) -> None:
        text = read_doc("bom-cheap.md")
        self.assertIn("1×3 digitaal", text)

    def test_architecture_and_troubleshooting_follow_digital_tcrt(self) -> None:
        self.assertIn("3-pins digitaal", read_doc("design.md"))
        troubleshooting = read_doc("troubleshooting.md")
        self.assertIn("`OUT` laag", troubleshooting)
        self.assertIn("`OUT` hoog", troubleshooting)


class SvgTests(unittest.TestCase):
    def setUp(self) -> None:
        self.svg_path = DOCS / "images" / "mounting_layout.svg"
        self.text = self.svg_path.read_text(encoding="utf-8")
        self.root = ET.parse(self.svg_path).getroot()

    def _socket_counts(self) -> dict[str, int]:
        counts: dict[str, int] = {}
        for elem in self.root.iter():
            part = elem.attrib.get("data-socket")
            if not part:
                continue
            pins = sum(1 for child in elem.iter() if local_name(child.tag) == "circle")
            counts[part] = counts.get(part, 0) + pins
        return counts

    def test_svg_is_valid_and_has_no_external_resources(self) -> None:
        for elem in self.root.iter():
            if local_name(elem.tag) in {"image", "script"}:
                self.fail(f"externe resource in SVG: <{local_name(elem.tag)}>")
            for name, value in elem.attrib.items():
                if local_name(name) == "href" and re.match(r"(https?:)?//", value):
                    self.fail(f"externe href in SVG: {value}")

    def test_socket_footprints_match_62_pins(self) -> None:
        counts = self._socket_counts()
        self.assertEqual(counts.get("esp32"), 30)
        self.assertEqual(counts.get("tb6612"), 16)
        self.assertEqual(counts.get("mpu"), 8)
        self.assertEqual(counts.get("buck"), 8)
        self.assertEqual(
            sum(counts.get(part, 0) for part in ("esp32", "tb6612", "mpu", "buck")),
            62,
        )

    def test_tcrt_svg_has_four_three_pin_modules(self) -> None:
        counts = self._socket_counts()
        self.assertEqual(counts.get("tcrt"), 12)
        self.assertEqual(self.text.count('data-socket="tcrt"'), 4)
        self.assertIn("1×3", self.text)
        self.assertIn("digitaal", self.text)

    def test_svg_labels_and_pad_notes_are_consistent(self) -> None:
        self.assertIn("2×15", self.text)
        self.assertIn("2×8", self.text)
        self.assertIn("8 pinnen", self.text)
        self.assertIn("2 per hoek", self.text)
        self.assertIn("62", self.text)
        self.assertNotIn("2×6", self.text)
        self.assertNotIn("1×4 socket", self.text)
        self.assertIn("motoruit → pads", self.text)
        self.assertIn("IN±/OUT±: opdruk", self.text)


if __name__ == "__main__":
    unittest.main()
