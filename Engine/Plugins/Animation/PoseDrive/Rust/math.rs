// Copyright (c) 2026 Westward Studio. All Rights Reserved.
//! The few math routines a `no_std` crate has to bring itself.

/// Square root of a finite, non-negative `f64`, correct to the last bit for the inputs this crate uses.
///
/// `core` has no `sqrt`; a Newton iteration from a bit-pattern estimate converges in a handful of steps and is exact
/// enough that the result rounds to the same `f32` as the C runtime's. Negative, NaN and infinite inputs return 0.0
/// (the caller checks for them first).
pub fn sqrt_f64(value: f64) -> f64 {
    if !(value > 0.0) || !value.is_finite() {
        return 0.0;
    }
    // Halving the exponent gives an estimate within a factor of about 1.5.
    let mut estimate = f64::from_bits((value.to_bits() >> 1) + (1023u64 << 51));
    let mut step = 0;
    while step < 8 {
        estimate = 0.5 * (estimate + value / estimate);
        step += 1;
    }
    estimate
}

/// Square root of a finite, non-negative `f32` (see [`sqrt_f64`]).
///
/// Where the CPU has a correctly rounded square-root instruction (x86-64 and AArch64 both do) it is used, which gives
/// the same result as the Newton route, only faster; search code takes a root per tree node.
pub fn sqrt_f32(value: f32) -> f32 {
    if !(value > 0.0) || !value.is_finite() {
        return 0.0;
    }
    #[cfg(target_arch = "x86_64")]
    {
        use core::arch::x86_64::{_mm_cvtss_f32, _mm_set_ss, _mm_sqrt_ss};
        // SAFETY: SSE is part of the x86-64 baseline.
        return unsafe { _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(value))) };
    }
    #[cfg(target_arch = "aarch64")]
    {
        use core::arch::aarch64::{vdup_n_f32, vget_lane_f32, vsqrt_f32};
        // SAFETY: NEON is part of the AArch64 baseline.
        return unsafe { vget_lane_f32::<0>(vsqrt_f32(vdup_n_f32(value))) };
    }
    #[allow(unreachable_code)]
    {
        sqrt_f64(value as f64) as f32
    }
}

/// The angle of the vector `(x, y)` from the +x axis, in radians in `(-pi, pi]`, like `f64::atan2`; `(0, 0)` gives 0.
///
/// `core` has no `atan2`. The ratio is folded into `[0, 1]`, halved twice with `atan(t) = 2 atan(t / (1 + sqrt(1 + t^2)))`
/// (which leaves `t <= 0.2`), and summed as the Taylor series, which is then accurate to about 1e-13.
pub fn atan2_f64(y: f64, x: f64) -> f64 {
    if !y.is_finite() || !x.is_finite() || (x == 0.0 && y == 0.0) {
        return 0.0;
    }
    let (ay, ax) = (if y < 0.0 { -y } else { y }, if x < 0.0 { -x } else { x });
    let swapped = ay > ax;
    let ratio = if swapped { ax / ay } else { ay / ax };
    let mut t = ratio;
    let mut fold = 0;
    while fold < 2 {
        t = t / (1.0 + sqrt_f64(1.0 + t * t));
        fold += 1;
    }
    let squared = t * t;
    let mut term = t;
    let mut sum = t;
    let mut n = 1;
    while n < 12 {
        term *= -squared;
        sum += term / (2 * n + 1) as f64;
        n += 1;
    }
    let mut angle = sum * 4.0;
    if swapped {
        angle = core::f64::consts::FRAC_PI_2 - angle;
    }
    if x < 0.0 {
        angle = core::f64::consts::PI - angle;
    }
    if y < 0.0 {
        -angle
    } else {
        angle
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn matches_the_standard_library_across_many_magnitudes() {
        let mut value = 1.0e-30f64;
        while value < 1.0e30 {
            let ours = sqrt_f64(value);
            let reference = value.sqrt();
            assert!((ours - reference).abs() <= reference * 4.0e-16, "{value}: {ours} vs {reference}");
            value *= 1.37;
        }
        for value in [0.25f32, 2.0, 3.0, 1.0e-6, 65504.0, 12345.678] {
            assert_eq!(sqrt_f32(value), value.sqrt(), "{value}");
        }
    }

    #[test]
    fn degenerate_inputs_give_zero() {
        assert_eq!(sqrt_f64(0.0), 0.0);
        assert_eq!(sqrt_f64(-4.0), 0.0);
        assert_eq!(sqrt_f64(f64::NAN), 0.0);
        assert_eq!(sqrt_f64(f64::INFINITY), 0.0);
        assert_eq!(sqrt_f32(f32::MIN_POSITIVE), f32::MIN_POSITIVE.sqrt());
    }

    #[test]
    fn exact_squares_are_exact() {
        for n in 1..2000u32 {
            let square = (n as f64) * (n as f64);
            assert_eq!(sqrt_f64(square), n as f64, "{n}");
        }
    }

    #[test]
    fn atan2_matches_the_standard_library_in_every_quadrant() {
        let mut worst = 0.0f64;
        let mut i = 0;
        while i < 720 {
            let angle = (i as f64) * core::f64::consts::PI / 360.0 - core::f64::consts::PI;
            for scale in [1.0e-6f64, 1.0, 3.5e4] {
                let (y, x) = (angle.sin() * scale, angle.cos() * scale);
                worst = worst.max((atan2_f64(y, x) - y.atan2(x)).abs());
            }
            i += 1;
        }
        assert!(worst < 1.0e-11, "{worst}");
        assert_eq!(atan2_f64(0.0, 0.0), 0.0);
        assert_eq!(atan2_f64(f64::NAN, 1.0), 0.0);
        assert!((atan2_f64(0.0, -1.0) - core::f64::consts::PI).abs() < 1.0e-12);
        assert!((atan2_f64(1.0, 0.0) - core::f64::consts::FRAC_PI_2).abs() < 1.0e-12);
    }
}
