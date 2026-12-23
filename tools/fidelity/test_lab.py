import tempfile
import copy
import json
from unittest.mock import patch
import unittest
from pathlib import Path
import numpy as np
import lab


class Measurements(unittest.TestCase):
    def test_render_timeout_preserves_log(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)/'failed.wav'
            error = lab.subprocess.TimeoutExpired(['renderer'],1,output=b'partial diagnostic')
            with patch.object(lab.subprocess,'run',side_effect=error):
                with self.assertRaises(lab.subprocess.TimeoutExpired):
                    lab.render(Path('/renderer'),Path('/input.wav'),out,
                               {'effect':'Test'},48000,{'Test':{}})
            self.assertIn('partial diagnostic',out.with_suffix('.log').read_text())

    def test_listening_pair_preserves_physical_and_matches_rms(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            a,b = root/'reference.wav',root/'candidate.wav'
            x = np.array([.6,-.6]*100,dtype=np.float32)
            lab.wavfile.write(a,48000,x);lab.wavfile.write(b,48000,x*2)
            out = root/'pair'
            lab.listening_pair(a,b,out,42)
            key = json.loads((out/'reveal.json').read_text())
            _,ma = lab.read_audio(out/'A-matched.wav')
            _,mb = lab.read_audio(out/'B-matched.wav')
            np.testing.assert_allclose(ma,mb)
            for label,info in key['labels'].items():
                self.assertEqual(lab.digest(out/f'{label}-physical.wav'),info['source_sha256'])

    def test_report_regression_and_missing_jobs(self):
        a = {'manifest_sha256':'m','matrix_sha256':'x','jobs':[
            {'id':'a','status':'measured','configuration':{},'input_sha256':'i',
             'channels':[{'rms_dbfs':-12.,'peak_dbfs':-6.}]}]}
        b = copy.deepcopy(a)
        self.assertEqual(lab.compare_reports(a,b,.1),[])
        a['corpus_sha256'] = b['corpus_sha256'] = 'same-audio-and-metadata'
        b['manifest_sha256'] = 'different-local-paths'
        self.assertEqual(lab.compare_reports(a,b,.1),[])
        b['jobs'][0]['channels'][0]['rms_dbfs'] += 1
        self.assertEqual(len(lab.compare_reports(a,b,.1)),1)
        b['jobs'] = []
        with self.assertRaises(ValueError): lab.compare_reports(a,b,.1)

    def test_per_metric_limits_detect_distortion_at_equal_rms(self):
        a = {'manifest_sha256':'m','matrix_sha256':'x','jobs':[
            {'id':'a','status':'measured','configuration':{},'input_sha256':'i',
             'channels':[{'rms_dbfs':-12.,'peak_dbfs':-6.}],
             'tones':[{'thd_ratio':.1}]}]}
        b = copy.deepcopy(a)
        b['jobs'][0]['tones'][0]['thd_ratio'] = .2
        limits = {'version':1,'jobs':{'a':[
            {'metric':'tones.0.thd_ratio','max_abs_delta':.001,'reason':'test budget'}]}}
        self.assertEqual(lab.compare_reports(a,b,.1),[])
        self.assertEqual(len(lab.compare_limits(a,b,limits)),1)
        limits['jobs']['a'] = []
        with self.assertRaises(ValueError): lab.compare_limits(a,b,limits)

    def test_default_limits_cover_every_metric_and_catch_breakup(self):
        a = {'manifest_sha256':'m','matrix_sha256':'x','jobs':[
            {'id':'a','status':'measured','configuration':{},'input_sha256':'i',
             'channels':[{'rms_dbfs':-12.,'peak_dbfs':-6.,'dc':0.,'bands_dbfs':{'20-120':-30.}}],
             'tones':[{'valid':True,'thd_ratio':.1,'even_ratio':.05,'odd_ratio':.08,
                       'nonharmonic_to_fundamental_db':-60.}]},
            {'id':'quiet','status':'measured','configuration':{},'input_sha256':'j',
             'channels':[{'rms_dbfs':-300.,'peak_dbfs':-300.,'dc':0.,'bands_dbfs':{}}],
             'tones':[{'valid':False,'reason':'floor'}]}]}
        limits = lab.make_limits(a)
        self.assertEqual(set(limits['jobs']), {'a','quiet'})
        self.assertEqual(lab.compare_limits(a,copy.deepcopy(a),limits),[])
        b = copy.deepcopy(a)
        b['jobs'][0]['tones'][0]['odd_ratio'] += .05
        self.assertEqual(len(lab.compare_limits(a,b,limits)),1)
        b = copy.deepcopy(a)
        b['jobs'][0]['channels'][0]['bands_dbfs']['20-120'] += .5
        self.assertEqual(len(lab.compare_limits(a,b,limits)),1)
        a['jobs'][1]['status'] = 'error'
        with self.assertRaises(ValueError): lab.make_limits(a)

    def test_cubic_thd(self):
        sr = 48000
        x = np.sin(2*np.pi*997*np.arange(sr*2)/sr)
        result = lab.tone_metrics(x + .2*x**3, sr, [997])
        self.assertAlmostEqual(result['thd_ratio'], .05/1.15, places=10)
        self.assertLess(result['even_ratio'], 1e-10)

    def test_comparison_keeps_opposite_setting_errors_separate(self):
        a = {'manifest_sha256':'m', 'matrix_sha256':'x', 'jobs':[]}
        for name, setting in [('quiet', 0.0), ('driven', 1.0)]:
            a['jobs'].append(dict(id=name, status='measured', input_sha256=name,
                                 configuration={'input_gain_db':-12 if setting == 0 else 12,
                                                'parameters':{'drive':setting}},
                                 parameters={'Test':{'drive':setting}},
                                 channels=[{'rms_dbfs':-12.,'peak_dbfs':-6.,'dc':0.}]))
        b = copy.deepcopy(a)
        b['jobs'][0]['channels'][0]['rms_dbfs'] -= .5
        b['jobs'][1]['channels'][0]['rms_dbfs'] += .5
        details = lab.comparison_details(a, b, lab.make_limits(a))
        self.assertEqual(len(lab.limit_failures(details)), 2)
        self.assertEqual([j['measurements'][0]['delta'] for j in details['jobs']], [-.5,.5])
        self.assertEqual(details['jobs'][1]['parameters']['Test']['drive'], 1.)
        with tempfile.TemporaryDirectory() as tmp:
            lab.write_comparison(Path(tmp), details)
            saved = json.loads((Path(tmp)/'comparison.json').read_text())
            self.assertEqual(saved, details)
            markdown = (Path(tmp)/'comparison.md').read_text()
            self.assertIn('quiet', markdown)
            self.assertIn('driven', markdown)
            self.assertIn('FAIL', markdown)
        b['jobs'].append(copy.deepcopy(b['jobs'][0]))
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            lab.compare_limits(a, b, lab.make_limits(a))

    def test_equal_rms_spectral_regression(self):
        sr = 48000
        t = np.arange(sr)/sr
        x,y = np.sin(2*np.pi*997*t),np.sin(2*np.pi*7000*t)
        a = {'manifest_sha256':'m','matrix_sha256':'x','jobs':[
            {'id':'a','status':'measured','configuration':{},'input_sha256':'i',
             'channels':[lab.basic(x,sr)]}]}
        b = copy.deepcopy(a)
        b['jobs'][0]['channels'] = [lab.basic(y,sr)]
        self.assertAlmostEqual(lab.basic(x,sr)['rms_dbfs'],lab.basic(y,sr)['rms_dbfs'])
        self.assertTrue(any('band' in f for f in lab.compare_reports(a,b,.1)))

    def test_silence_and_invalid_data(self):
        self.assertFalse(lab.tone_metrics(np.zeros(48000), 48000, [997])['valid'])
        self.assertIsNone(lab.compare_audio(np.zeros(4),np.ones(4)*1e-8,48000)['physical_residual_db'])
        for x in [np.array([1.]), np.array([0., np.nan])]:
            with self.assertRaises(ValueError): lab.basic(x, 48000)
        with self.assertRaises(ValueError): lab.tone_metrics(np.zeros(48000),48000,[24000])

    def test_two_tone_intermodulation(self):
        sr = 48000
        t = np.arange(sr)/sr
        x = np.sin(2*np.pi*997*t)+np.sin(2*np.pi*1201*t)
        linear = lab.tone_metrics(x,sr,[997,1201])
        quadratic = lab.tone_metrics(x+.1*x*x,sr,[997,1201])
        self.assertLess(linear['imd_order_2_3_ratio'],1e-10)
        self.assertAlmostEqual(quadratic['imd_order_2_3_ratio'],.1,places=10)

    def test_physical_and_listening_levels_are_separate(self):
        x = np.array([[.1],[-.1]])
        result = lab.compare_audio(x, 2*x, 48000)
        self.assertAlmostEqual(result['level_delta_db'], 6.020599913)
        self.assertLess(result['level_matched_residual_db'], -200)
        self.assertAlmostEqual(result['physical_residual_db'], 0)
        with self.assertRaises(ValueError): lab.compare_audio(x,x[:1],48000)

    def test_corpus_reproducibility_and_tampering(self):
        with tempfile.TemporaryDirectory() as tmp:
            a,b = Path(tmp)/'a',Path(tmp)/'b'
            lab.corpus(a); lab.corpus(b)
            self.assertEqual(lab.digest(a/'noise.wav'),lab.digest(b/'noise.wav'))
            lab.validate_manifest(a/'manifest.json')
            with (a/'noise.wav').open('ab') as f: f.write(b'changed')
            with self.assertRaisesRegex(ValueError,'hash mismatch'):
                lab.validate_manifest(a/'manifest.json')


if __name__ == '__main__': unittest.main()
