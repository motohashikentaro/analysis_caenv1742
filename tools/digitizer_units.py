"""Nominal V1742 input units; DS3159 rev.2 pp.1,3 (12 bit, 1 Vpp, 50 ohm).

Charge is the positive negative-pulse area already integrated in ADC*sample.
This gives digitizer-input charge, without amplifier/sensor gain correction.
"""
from dataclasses import dataclass, asdict
import math


@dataclass(frozen=True)
class DigitizerUnits:
    full_scale_v: float = 1.0
    sampling_rate_gsps: float = 5.0
    impedance_ohm: float = 50.0

    def __post_init__(self):
        if not all(math.isfinite(v) and v > 0 for v in asdict(self).values()):
            raise ValueError('Digitizer range, sampling rate and impedance must be finite and positive')

    @property
    def mv_per_adc(self):
        return self.full_scale_v * 1000 / 4096

    @property
    def coulomb_per_adc_sample(self):
        return self.full_scale_v / 4096 / (self.sampling_rate_gsps * 1e9) / self.impedance_ohm

    def adc_to_mv(self, value):
        return value * self.mv_per_adc

    def charge_to_coulomb(self, value):
        return value * self.coulomb_per_adc_sample

    def metadata(self):
        return dict(asdict(self), adc_bits=12, mv_per_adc=self.mv_per_adc,
                    coulomb_per_adc_sample=self.coulomb_per_adc_sample,
                    charge_unit='C', source_charge_unit='ADC*sample',
                    reference='external/DS3159_742_Digitizer_Family_r2_w.pdf, pp.1,3',
                    definition='Positive pulse area / input impedance; nominal sample interval; no gain correction')
