//! Arithmetic that gives the same bits on every PC. The C library picks its sine by the processor.

pub fn length(x: f32, y: f32) -> f32 {
    (x * x + y * y).sqrt()
}

/// Sine and cosine of an angle in degrees.
pub fn sin_cos(degrees: f32) -> (f32, f32) {
    let r = degrees as f64 * std::f64::consts::PI / 180.0;
    (libm::sin(r) as f32, libm::cos(r) as f32)
}

/// Direction of a vector in degrees.
pub fn angle(x: f32, y: f32) -> f32 {
    (libm::atan2(y as f64, x as f64) * 180.0 / std::f64::consts::PI) as f32
}
