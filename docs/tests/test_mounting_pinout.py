"""Consistentiechecks voor het montageplan en de pin-layouts (#85).

Deze tests bewaken de afspraken uit issue #85:
- ESP32 2x15, TB6612 2x8, MPU 1x8 en buck 8 pinnen (2 per hoek) = 62 on-board.
- TCRT5000 is een 3-pins digitale module op 3V3, OUT direct op de GPIO.
- De SVG is geldig, heeft de juiste socket-footprints en geen externe resources.

Draaien: python3 -m unittest discover -s docs/tests -p 'test_*.py'
"""

from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"


def read_doc(name: str) -> str:
    return (DOCS / name).read_text(encoding="utf-8")


def local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


class MountingPinLayoutTests(unittest.TestCase):
    def setUp(self) -> None:
        self.mounting = read_doc("mounting.md")

    def test_socket_plan_uses_real_modules(self) -> None:
        text = self.mounting
        self.assertIn("2× 15 = **30**", text)
        self.assertIn("2× 8 = **16**", text)
        self.assertIn("1× 8 = **8**", text)
        self.assertIn("**8** (**2 per hoek**)", text)
        self.assertIn("30 + 16 + 8 + 8 = 62", text)
        self.assertIn("**62 pinnen**", text)
        self.assertIn("Twee strips van 40 pinnen", text)

    def test_old_socket_assumptions_are_gone(self) -> None:
        text = self.mounting
        self.assertIsNone(re.search(r"2\s*[×x]\s*6", text))
        self.assertNotIn("54 pinnen", text)
        self.assertNotIn("58 pinnen", text)

    def test_tb6612_power_and_motor_outputs_are_not_in_socket(self) -> None:
        tb6612 = next(
            line
            for line in self.mounting.splitlines()
            if "| **TB6612FNG** |" in line and "headerposities" in line
        )
        self.assertIn("2× 8", tb6612)
        self.assertIn("VM", tb6612)
        self.assertIn("aparte 2-pins klem", tb6612)
        self.assertIn("AO1/AO2/BO1/BO2", tb6612)
        self.assertIn("opgedrukt", tb6612)

    def test_buck_nets_and_socket(self) -> None:
        buck = next(
            line
            for line in self.mounting.splitlines()
            if "| **MP1584 buck** |" in line and "Vier netten" in line
        )
        self.assertIn("2 per hoek", buck)
        self.assertIn("4× 2-pins", buck)
        self.assertIn("IN+", buck)
        self.assertIn("IN−", buck)
        self.assertIn("OUT+", buck)
        self.assertIn("OUT−", buck)
        self.assertIn("socket", buck)

    def test_tcrt_is_digital_three_pin_and_direct(self) -> None:
        text = self.mounting
        tcrt = next(
            line for line in text.splitlines() if "| **TCRT5000 ×4** |" in line
        )
        self.assertIn("1× 3", tcrt)
        self.assertIn("JST-XH 3p", tcrt)
        self.assertIn("3-pins digitaal", tcrt)
        self.assertIn("geen deler", tcrt)
        self.assertIn("binair", tcrt)
        self.assertIn("34/35/36/39", tcrt)

        self.assertNotIn("analoge sensoren (accu 33, TCRT", text)
        self.assertNotIn("1× 4 per stuk | 4× **JST-XH 4p**", text)


class OtherDocsConsistencyTests(unittest.TestCase):
    def test_wiring_describes_tcrt_as_digital(self) -> None:
        text = read_doc("wiring.md")
        self.assertIn("TCRT5000", text)
        self.assertIn("3-pins digitaal", text)
        self.assertIn("VCC", text)
        self.assertIn("GND", text)
        self.assertIn("OUT", text)
        self.assertIn("geen deler", text)
        self.assertNotIn("TCRT5000 Line Sensors (4x) - ALLE OP ADC1", text)
        self.assertNotIn("analoge uitgang", text)

    def test_pinout_reference_describes_tcrt_as_digital(self) -> None:
        text = read_doc("pinout_reference.md")
        self.assertIn("TCRT5000 LINE SENSORS", text)
        self.assertIn("Digitaal", text)
        self.assertIn("1×3", text)
        self.assertIn("VCC/GND/OUT", text)
        self.assertIn("geen deler", text)
        self.assertNotIn("ADC1_CH0", text)
        self.assertNotIn("ADC1_CH3", text)
        self.assertNotIn("ADC1_CH6", text)
        self.assertNotIn("ADC1_CH7", text)

    def test_bom_notes_module_print_as_source_of_truth(self) -> None:
        text = read_doc("bom.md")
        self.assertIn("62 pinnen", text)
        self.assertIn("2×8", text)
        self.assertIn("2 per hoek", text)
        self.assertIn("1×3", text)
        self.assertIn("moduleopdruk", text)
        self.assertNotIn("54 pinnen", text)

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

    def test_svg_labels_are_consistent(self) -> None:
        self.assertIn("2×15", self.text)
        self.assertIn("2×8", self.text)
        self.assertIn("8 pinnen", self.text)
        self.assertIn("2 per hoek", self.text)
        self.assertIn("62", self.text)
        self.assertNotIn("2×6", self.text)
        self.assertNotIn("1×4 socket", self.text)


if __name__ == "__main__":
    unittest.main()