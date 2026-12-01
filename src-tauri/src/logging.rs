#![allow(
    clippy::uninlined_format_args,
    clippy::or_fun_call,
    clippy::single_char_pattern
)]

use nu_ansi_term::{Color, Style};
use tracing::{Level, field::Visit};

pub fn now_str() -> String {
    format!(
        "{:02}:{:02}:{:02}.{:03}",
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .expect("Time went backwards")
            .as_secs()
            % 86400
            / 3600,
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .expect("Time went backwards")
            .as_secs()
            % 3600
            / 60,
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .expect("Time went backwards")
            .as_secs()
            % 60,
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .expect("Time went backwards")
            .subsec_millis()
    )
}

#[inline]
fn hone_file(file: &str) -> String {
    let mut string = file.to_string();
    #[cfg(windows)]
    {
        string = string.replace("\\", "/");
    }
    const REPLACEMENTS: [(&str, &str); 1] = [("src-tauri/", "gui/")];
    for (from, to) in REPLACEMENTS.iter() {
        if string.contains(from) {
            string = string.replace(from, to);
        }
    }
    string
}

#[derive(Default)]
struct MetaVisitor {
    pub message: String,
}
impl Visit for MetaVisitor {
    fn record_debug(&mut self, field: &tracing::field::Field, value: &dyn std::fmt::Debug) {
        if field.name() == "message" {
            self.message = format!("{:?}", value);
        }
    }
}
impl MetaVisitor {
    pub fn message(&self) -> String {
        self.message.clone().replace('"', "")
    }
}

fn fill_string(left_aligned: bool, width: usize, mut s: String) -> String {
    if s.len() > width {
        return s;
    }
    if left_aligned {
        s.extend(std::iter::repeat_n(' ', width - s.len()));
    } else {
        let spaces = std::iter::repeat_n(' ', width - s.len());
        s.insert_str(0, &spaces.collect::<String>());
    }
    s
}

pub struct CompactFormatter {
    pub ansicolor: bool,
}

impl<S, N> tracing_subscriber::fmt::FormatEvent<S, N> for CompactFormatter
where
    S: tracing::Subscriber + for<'a> tracing_subscriber::registry::LookupSpan<'a>,
    N: for<'a> tracing_subscriber::fmt::FormatFields<'a> + 'static,
{
    fn format_event(
        &self,
        _ctx: &tracing_subscriber::fmt::FmtContext<'_, S, N>,
        mut writer: tracing_subscriber::fmt::format::Writer<'_>,
        event: &tracing::Event<'_>,
    ) -> std::fmt::Result {
        let meta = event.metadata();

        let mut visitor = MetaVisitor::default();
        event.record(&mut visitor);

        let level_str = match *meta.level() {
            Level::TRACE => "TRACE",
            Level::DEBUG => "DEBUG",
            Level::INFO => "INFO ",
            Level::WARN => "WARN ",
            Level::ERROR => "ERROR",
        };

        let style = match *meta.level() {
            Level::TRACE => Style::new().fg(Color::Purple),
            Level::DEBUG => Style::new().fg(Color::Blue),
            Level::INFO => Style::new().fg(Color::Green),
            Level::WARN => Style::new().fg(Color::Yellow),
            Level::ERROR => Style::new().fg(Color::Red),
        };

        let now_str = now_str();
        let message = visitor.message();
        let mut target = hone_file(meta.file().unwrap_or("unknown"));
        if let Some(line) = meta.line() {
            target.push_str(&format!(":{}", line));
        }

        if self.ansicolor {
            write!(writer, "{}| ", style.paint(level_str))?;
        } else {
            write!(writer, "{}| ", level_str)?;
        }
        write!(writer, "{}| ", now_str)?;
        write!(writer, "{}| ", fill_string(true, 32, target))?;
        write!(writer, "{}", message)?;
        writer.write_char('\n')?;

        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::CompactFormatter;
    use std::io::{self, Write};
    use std::sync::{Arc, Mutex};

    struct CaptureWriter(Arc<Mutex<Vec<u8>>>);

    impl Write for CaptureWriter {
        fn write(&mut self, data: &[u8]) -> io::Result<usize> {
            self.0.lock().unwrap().extend_from_slice(data);
            Ok(data.len())
        }

        fn flush(&mut self) -> io::Result<()> {
            Ok(())
        }
    }

    fn capture_log(log: impl FnOnce()) -> String {
        let output = Arc::new(Mutex::new(Vec::new()));
        let writer = Arc::clone(&output);
        let subscriber = tracing_subscriber::fmt()
            .with_writer(move || CaptureWriter(Arc::clone(&writer)))
            .event_format(CompactFormatter { ansicolor: false })
            .finish();
        tracing::subscriber::with_default(subscriber, log);
        let bytes = output.lock().unwrap().clone();
        String::from_utf8(bytes).unwrap()
    }

    #[test]
    fn formats_native_log_with_source_location() {
        let output = capture_log(|| tracing::info!("native host message"));
        assert!(output.contains("INFO "), "expected info level: {output}");
        assert!(
            output.contains("logging.rs:"),
            "expected source line: {output}"
        );
        assert!(
            output.contains("native host message"),
            "expected message: {output}"
        );
    }

    #[test]
    fn formats_forwarded_server_diagnostics() {
        let output = capture_log(|| {
            let line = "server diagnostic";
            tracing::warn!(target: "choreo_server", "{line}");
        });
        assert!(output.contains("WARN "), "expected warning level: {output}");
        assert!(
            output.contains("server diagnostic"),
            "expected server message: {output}"
        );
    }
}
