import tempfile
from pathlib import Path
import unittest
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_gta2_array_callbacks import missing_callbacks


class ArrayCallbacks(unittest.TestCase):
    def check_source(self, declarations, pushes, helper):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "recomp_funcs.h").write_text(declarations)
            body = "void sub_00401000(void) {\n" + "".join(f"PUSH32(esp, {p});\n" for p in pushes)
            body += f"RECOMP_CALL(sub_{helper});\n}}\n"
            (root / "recomp_0000.c").write_text(body)
            return missing_callbacks(root)

    def test_missing_array_destructor(self):
        missing, checked = self.check_source("", ["0x0045AE10u", "0x32u", "0x96u", "ecx"], "004D69F7")
        self.assertEqual(set(missing), {0x45AE10})
        self.assertEqual(checked, {0x45AE10})

    def test_both_constructor_callbacks_present(self):
        missing, checked = self.check_source("void sub_00433830(void);\nvoid sub_00433840(void);\n",
            ["esi", "0x00433840u", "0x00433830u", "0x64u", "3", "ecx"], "004D6925")
        self.assertEqual(missing, {})
        self.assertEqual(checked, {0x433830, 0x433840})

    def test_noncallback_arguments_are_not_entries(self):
        missing, checked = self.check_source("", ["eax", "0x00401000u", "0x00402000u", "ecx"], "004D69F7")
        self.assertEqual(missing, {})
        self.assertEqual(checked, set())


if __name__ == "__main__":
    unittest.main()
