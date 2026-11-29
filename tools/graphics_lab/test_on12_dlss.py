"""DLSS availability is distinct from verified inference; no GPU or SDK starts."""
import unittest
from . import on12_dlss as dlss


class Tests(unittest.TestCase):
    def report(self,available=False):
        base=dict(passed=True,availability_probe=True,sdk_executed=True,game_executed=False,synthetic_only=True,shutdown_passed=True,available=available,inference_executed=available)
        if available:base.update(frames=4,recorded=4,changed_rgb_pixels=200,minimum=.2,maximum=.8)
        else:base.update(frames=0,initialize_hr=-2005270524,requirements_result=0xbad00002,support=0xffffffff,init_result=0xbad00001)
        return base

    def test_real_unavailability_never_counts_as_inference(self):
        value=self.report();dlss.validate_result(value)
        value['inference_executed']=True
        with self.assertRaises(ValueError):dlss.validate_result(value)

    def test_invalid_arguments_are_not_unavailability(self):
        value=self.report();value['initialize_hr']=-2147024809
        with self.assertRaises(ValueError):dlss.validate_result(value)
        value['initialize_hr']=-2147467259;value['init_result']=0xbad00005
        with self.assertRaises(ValueError):dlss.validate_result(value)
        value['init_result']=0xbad00001;dlss.validate_result(value)

    def test_supported_feature_needs_real_output_response(self):
        value=self.report(True);dlss.validate_result(value)
        for key,bad in (('inference_executed',False),('frames',0),('recorded',3),('changed_rgb_pixels',0),('maximum',float('nan')),('minimum',float('-inf'))):
            changed={**value,key:bad}
            with self.subTest(key=key),self.assertRaises(ValueError):dlss.validate_result(changed)

    def test_failed_shutdown_is_never_success(self):
        for available in (False,True):
            value=self.report(available);value['shutdown_passed']=False
            with self.assertRaises(ValueError):dlss.validate_result(value)


if __name__=='__main__':unittest.main()
