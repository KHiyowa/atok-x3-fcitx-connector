from pathlib import Path
import os
import subprocess
import unittest


ROOT=Path(__file__).resolve().parents[2]


class PropertyAuxBuild(unittest.TestCase):
    def test_check_target_runs_style_query_contract(self):
        plan=subprocess.run(['make','-n','check-propertyaux'],cwd=ROOT,check=True,text=True,capture_output=True)
        self.assertIn('./test_style_queries',plan.stdout)

    def test_native_bridge_build_and_mock_contract(self):
        subprocess.run(['sh',str(ROOT/'tools/build_propertyaux.sh')],cwd=ROOT,check=True)
        output=ROOT/'build/propertyaux'
        for name in ('propertyaux-launcher','libiiimcf.so.3','libiiimp.so.1','test_style_queries'):
            self.assertTrue((output/name).is_file(),name)
        subprocess.run([str(output/'propertyaux-launcher'),str(output/'test_style_queries')],
                       cwd=output,check=True,timeout=15)


if __name__=='__main__':
    unittest.main()
