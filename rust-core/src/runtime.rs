//! Bounded runtime foundations shared by the future Rust-owned application layer.
//! These types are intentionally platform-independent and do not change the C ABI.

use core::cmp::Ordering;

pub const FRAME_SAMPLE_CAPACITY: usize = 120;
pub const DIAGNOSTIC_CAPACITY: usize = 128;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DiagnosticSeverity {
    Info,
    Warning,
    Error,
    Fatal,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct DiagnosticEvent {
    pub frame: u64,
    pub code: u32,
    pub severity: u8,
    pub subsystem: u8,
    pub reserved: u16,
}

impl DiagnosticEvent {
    pub fn new(frame: u64, code: u32, severity: DiagnosticSeverity, subsystem: u8) -> Self {
        let severity = match severity {
            DiagnosticSeverity::Info => 0,
            DiagnosticSeverity::Warning => 1,
            DiagnosticSeverity::Error => 2,
            DiagnosticSeverity::Fatal => 3,
        };
        Self { frame, code, severity, subsystem, reserved: 0 }
    }
}

/// Fixed-capacity diagnostic history. Pushing never allocates and overwrites
/// the oldest entry when full, which keeps error reporting safe under pressure.
#[derive(Clone)]
pub struct DiagnosticLog {
    entries: [DiagnosticEvent; DIAGNOSTIC_CAPACITY],
    next: usize,
    len: usize,
}

impl Default for DiagnosticLog {
    fn default() -> Self {
        Self { entries: [DiagnosticEvent::default(); DIAGNOSTIC_CAPACITY], next: 0, len: 0 }
    }
}

impl DiagnosticLog {
    pub fn push(&mut self, event: DiagnosticEvent) {
        self.entries[self.next] = event;
        self.next = (self.next + 1) % DIAGNOSTIC_CAPACITY;
        self.len = (self.len + 1).min(DIAGNOSTIC_CAPACITY);
    }

    pub fn len(&self) -> usize { self.len }

    pub fn is_empty(&self) -> bool { self.len == 0 }

    /// Returns events oldest-first into the caller-provided output slice.
    pub fn copy_ordered(&self, output: &mut [DiagnosticEvent]) -> usize {
        let count = self.len.min(output.len());
        let oldest = (self.next + DIAGNOSTIC_CAPACITY - self.len) % DIAGNOSTIC_CAPACITY;
        for (index, slot) in output.iter_mut().take(count).enumerate() {
            *slot = self.entries[(oldest + index) % DIAGNOSTIC_CAPACITY];
        }
        count
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct RuntimeConfig {
    pub target_fps: u16,
    pub render_distance_chunks: u8,
    pub worker_threads: u8,
    pub memory_budget_mb: u16,
    pub adaptive_quality: bool,
}

impl Default for RuntimeConfig {
    fn default() -> Self {
        Self {
            target_fps: 60,
            render_distance_chunks: 8,
            worker_threads: 2,
            memory_budget_mb: 512,
            adaptive_quality: true,
        }
    }
}

impl RuntimeConfig {
    /// Clamp persisted or externally supplied values to safe device-independent limits.
    pub fn validated(self) -> Self {
        Self {
            target_fps: match self.target_fps {
                0..=20 => 20,
                21..=120 => self.target_fps,
                _ => 120,
            },
            render_distance_chunks: self.render_distance_chunks.clamp(2, 24),
            worker_threads: self.worker_threads.clamp(1, 8),
            memory_budget_mb: self.memory_budget_mb.clamp(128, 4096),
            adaptive_quality: self.adaptive_quality,
        }
    }
}

/// Small allocation-free frame-time window for diagnostics and performance
/// comparisons. It is telemetry only; it never changes simulation delta time.
#[derive(Clone, Copy, Debug)]
pub struct FrameMetrics {
    samples: [f32; FRAME_SAMPLE_CAPACITY],
    next: usize,
    len: usize,
}

impl Default for FrameMetrics {
    fn default() -> Self {
        Self { samples: [0.0; FRAME_SAMPLE_CAPACITY], next: 0, len: 0 }
    }
}

impl FrameMetrics {
    pub fn record_seconds(&mut self, seconds: f32) {
        if !seconds.is_finite() || seconds <= 0.0 { return; }
        self.samples[self.next] = seconds.min(1.0);
        self.next = (self.next + 1) % FRAME_SAMPLE_CAPACITY;
        self.len = (self.len + 1).min(FRAME_SAMPLE_CAPACITY);
    }

    pub fn sample_count(&self) -> usize { self.len }

    pub fn average_fps(&self) -> Option<f32> {
        if self.len == 0 { return None; }
        let total: f32 = self.samples[..self.len].iter().sum();
        let average = total / self.len as f32;
        (average > 0.0).then_some(1.0 / average)
    }

    pub fn percentile_frame_ms(&self, percentile: u8) -> Option<f32> {
        if self.len == 0 { return None; }
        let mut values = [0.0f32; FRAME_SAMPLE_CAPACITY];
        for (index, value) in values.iter_mut().take(self.len).enumerate() {
            *value = self.samples[index];
        }
        values[..self.len].sort_by(|a, b| a.partial_cmp(b).unwrap_or(Ordering::Equal));
        let p = percentile.min(100) as usize;
        let index = ((self.len - 1) * p + 99) / 100;
        Some(values[index] * 1000.0)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn runtime_config_clamps_invalid_ranges() {
        let config = RuntimeConfig {
            target_fps: 255,
            render_distance_chunks: 0,
            worker_threads: 0,
            memory_budget_mb: 20,
            adaptive_quality: true,
        }.validated();
        assert_eq!(config.target_fps, 120);
        assert_eq!(config.render_distance_chunks, 2);
        assert_eq!(config.worker_threads, 1);
        assert_eq!(config.memory_budget_mb, 128);
    }

    #[test]
    fn diagnostic_log_is_bounded_and_returns_oldest_first() {
        let mut log = DiagnosticLog::default();
        for frame in 0..(DIAGNOSTIC_CAPACITY as u64 + 3) {
            log.push(DiagnosticEvent::new(frame, 7, DiagnosticSeverity::Warning, 2));
        }
        let mut output = [DiagnosticEvent::default(); DIAGNOSTIC_CAPACITY];
        assert_eq!(log.copy_ordered(&mut output), DIAGNOSTIC_CAPACITY);
        assert_eq!(output[0].frame, 3);
        assert_eq!(output[DIAGNOSTIC_CAPACITY - 1].frame, DIAGNOSTIC_CAPACITY as u64 + 2);
    }

    #[test]
    fn frame_metrics_ignore_invalid_samples_and_report_percentiles() {
        let mut metrics = FrameMetrics::default();
        metrics.record_seconds(f32::NAN);
        metrics.record_seconds(0.0);
        metrics.record_seconds(1.0 / 60.0);
        metrics.record_seconds(1.0 / 30.0);
        assert_eq!(metrics.sample_count(), 2);
        assert!(metrics.average_fps().unwrap() > 39.0);
        assert!(metrics.percentile_frame_ms(95).unwrap() >= 33.0);
    }
}
