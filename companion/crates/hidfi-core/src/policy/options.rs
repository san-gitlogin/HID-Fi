//! Programs that only look, until an option says otherwise: `rg --pre x` runs x on every file, `uniq a b` writes b. Found by
//! going through all of them (2026-12-24). Of the three with hundreds of options (curl, wget, yt-dlp) only those known to be
//! harmless pass; one nobody has looked at is asked about.

use super::{opt, scratch, when, Kind, Kind::*};

pub(super) fn of(p: &str, a: &[&str]) -> Kind {
    let writes = |yes: bool| when(yes, Change, Look);
    let runs = |yes: bool| when(yes, Danger, Look);
    match p {
        "rg" => runs(opt(a, "", &["--pre", "--hostname-bin"])),
        "man" => runs(opt(a, "PHC", &["--pager", "--html", "--config-file"])),
        "sort" => runs(opt(a, "", &["--compress-program"])),
        "jobs" => runs(opt(a, "x", &[])),
        "ss" => runs(opt(a, "K", &["--kill"])),
        "dmesg" => runs(opt(
            a,
            "cCDEn",
            &[
                "--clear",
                "--read-clear",
                "--console-off",
                "--console-on",
                "--console-level",
            ],
        )),
        "uniq" => writes(names(a, "fsw").len() > 1),
        "xxd" => writes(names(a, "cglnosR").len() > 1),
        "file" => writes(opt(a, "C", &["--compile"])),
        "xmllint" => {
            writes(a.iter().any(|x| ["-o", "-output"].contains(x)) || opt(a, "", &["--output"]))
        }
        "ffprobe" => writes(a.iter().any(|x| ["-o", "-report"].contains(x))),
        "mdls" => writes(a.windows(2).any(|w| w[0].starts_with("-pl") && !fine(w[1]))),
        "dns-sd" => writes(a.iter().any(|x| ["-R", "-P"].contains(x))),
        "say" => writes(opt(a, "o", &["--output-file"])),
        "curl" => each(a, CURL).max(when(
            a.iter().any(|x| x.contains("%output"))
                || a.windows(2)
                    .any(|w| w[0].ends_with('H') && w[1].starts_with('@')),
            Change,
            Look,
        )),
        "wget" => each(a, WGET),
        "yt-dlp" => each(a, YT_DLP),
        _ => Look,
    }
}

/// Where a file may go without a question.
fn fine(t: &str) -> bool {
    ["/dev/null", "-", "/dev/stdout", "/dev/stderr"].contains(&t) || scratch(t)
}

/// What stands there beside the options; `takes`: the short ones whose value is a word of its own.
fn names<'a>(a: &[&'a str], takes: &str) -> Vec<&'a str> {
    let (mut out, mut i, mut rest) = (Vec::new(), 0, false);
    while i < a.len() {
        let x = a[i];
        if rest || !x.starts_with('-') || x == "-" {
            out.push(x);
        } else if x == "--" {
            rest = true;
        } else if x.len() == 2 && takes.contains(&x[1..]) {
            i += 1;
        }
        i += 1;
    }
    out
}

struct Known {
    /// Short options without a value, and with one.
    flags: &'static str,
    values: &'static str,
    /// Long options. `=`: takes a value; `>`: takes the name of a file it writes.
    long: &'static [&'static str],
    /// Short options that write the file they name.
    files: &'static str,
}

/// Only known options, and what they write goes where a file may go.
fn each(a: &[&str], k: Known) -> Kind {
    let mut i = 0;
    while i < a.len() {
        let x = a[i];
        i += 1;
        if let Some(l) = x.strip_prefix("--") {
            if l.is_empty() {
                break;
            }
            let (n, given) = l.split_once('=').map_or((l, None), |(n, v)| (n, Some(v)));
            let Some(o) = k.long.iter().find(|o| o.trim_end_matches(['=', '>']) == n) else {
                return Change;
            };
            if o.ends_with(['=', '>']) {
                let v = given.or_else(|| a.get(i).copied()).unwrap_or("");
                i += usize::from(given.is_none());
                if o.ends_with('>') && !fine(v) {
                    return Change;
                }
            }
        } else if x.len() > 1 && x.starts_with('-') {
            for (at, c) in x.char_indices().skip(1) {
                let own = &x[at + c.len_utf8()..];
                if k.files.contains(c) || k.values.contains(c) {
                    let v = if own.is_empty() {
                        a.get(i).copied().unwrap_or("")
                    } else {
                        own
                    };
                    i += usize::from(own.is_empty());
                    if k.files.contains(c) && !fine(v) {
                        return Change;
                    }
                    break;
                }
                if !k.flags.contains(c) {
                    return Change;
                }
            }
        }
    }
    Look
}

// `-X`, `-d`, `-F`, `-T`, `-K`: judged where a request that sends something is.
const CURL: Known = Known {
    flags: "sSfLIikvgGNqZ#0123446",
    values: "mAHerwXbCxy",
    files: "oDc",
    long: &[
        "silent",
        "show-error",
        "fail",
        "fail-with-body",
        "fail-early",
        "location",
        "head",
        "include",
        "insecure",
        "verbose",
        "compressed",
        "globoff",
        "get",
        "no-buffer",
        "disable",
        "parallel",
        "progress-bar",
        "no-progress-meter",
        "path-as-is",
        "http1.0",
        "http1.1",
        "http2",
        "http3",
        "ipv4",
        "ipv6",
        "tlsv1.2",
        "tlsv1.3",
        "ssl-reqd",
        "raw",
        "no-keepalive",
        "retry-all-errors",
        "retry-connrefused",
        "help",
        "version",
        "next",
        "max-time=",
        "connect-timeout=",
        "user-agent=",
        "header=",
        "referer=",
        "range=",
        "write-out=",
        "request=",
        "url=",
        "retry=",
        "retry-delay=",
        "retry-max-time=",
        "max-filesize=",
        "max-redirs=",
        "limit-rate=",
        "speed-time=",
        "speed-limit=",
        "cookie=",
        "resolve=",
        "noproxy=",
        "proto=",
        "proto-redir=",
        "proto-default=",
        "interface=",
        "output>",
        "dump-header>",
        "cookie-jar>",
        "trace>",
        "trace-ascii>",
        "stderr>",
        "libcurl>",
        "etag-save>",
        "hsts>",
        "alt-svc>",
    ],
};

const WGET: Known = Known {
    flags: "qSvdnHc46",
    values: "TtUQw",
    files: "O",
    long: &[
        "quiet",
        "no-verbose",
        "verbose",
        "spider",
        "server-response",
        "no-check-certificate",
        "show-progress",
        "no-cache",
        "content-on-error",
        "timeout=",
        "tries=",
        "user-agent=",
        "header=",
        "max-redirect=",
        "referer=",
        "progress=",
        "connect-timeout=",
        "read-timeout=",
        "dns-timeout=",
        "output-document>",
        "version",
        "help",
        "inet4-only",
        "inet6-only",
    ],
};

const YT_DLP: Known = Known {
    flags: "sjJFqivegk46h",
    values: "OIfSRo",
    files: "",
    long: &[
        "flat-playlist",
        "no-flat-playlist",
        "print=",
        "simulate",
        "dump-json",
        "dump-single-json",
        "skip-download",
        "quiet",
        "no-warnings",
        "verbose",
        "ignore-errors",
        "no-abort-on-error",
        "abort-on-error",
        "no-playlist",
        "yes-playlist",
        "playlist-end=",
        "playlist-start=",
        "playlist-items=",
        "playlist-reverse",
        "playlist-random",
        "lazy-playlist",
        "no-lazy-playlist",
        "max-downloads=",
        "match-filter=",
        "match-filters=",
        "break-match-filters=",
        "break-on-reject",
        "match-title=",
        "reject-title=",
        "date=",
        "dateafter=",
        "datebefore=",
        "min-views=",
        "max-views=",
        "age-limit=",
        "socket-timeout=",
        "retries=",
        "extractor-retries=",
        "extractor-args=",
        "user-agent=",
        "referer=",
        "add-header=",
        "add-headers=",
        "default-search=",
        "geo-bypass",
        "geo-bypass-country=",
        "xff=",
        "format=",
        "format-sort=",
        "output=",
        "progress",
        "no-progress",
        "newline",
        "no-cache-dir",
        "ignore-config",
        "no-config",
        "ignore-no-formats-error",
        "live-from-start",
        "no-live-from-start",
        "no-check-certificates",
        "no-check-formats",
        "check-formats",
        "force-ipv4",
        "force-ipv6",
        "encoding=",
        "impersonate=",
        "sleep-requests=",
        "sleep-interval=",
        "color=",
        "no-colors",
        "get-title",
        "get-id",
        "get-url",
        "get-description",
        "get-duration",
        "get-filename",
        "get-format",
        "get-thumbnail",
        "list-formats",
        "list-subs",
        "list-thumbnails",
        "list-extractors",
        "extractor-descriptions",
        "version",
        "help",
        "no-update",
        "no-simulate",
        "exec=",
    ],
};
