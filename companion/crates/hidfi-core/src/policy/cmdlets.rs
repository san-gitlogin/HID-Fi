//! What each PowerShell command, method and .NET member does, for `powershell.rs`. Not listed = `Change` for a command,
//! `Danger` for a method or a .NET member (they reach everything Windows has).

use super::powershell::{judge, scratch};
use super::{simple, when, Kind, Kind::*, MAX_DEPTH, RUNTIME};

/// 5.1's own short names; `curl` and `wget` are Invoke-WebRequest there, `sc` is Set-Content.
const ALIASES: &[(&str, &str)] = &[
    ("%", "foreach-object"),
    ("foreach", "foreach-object"),
    ("?", "where-object"),
    ("where", "where-object"),
    ("ac", "add-content"),
    ("cat", "get-content"),
    ("gc", "get-content"),
    ("type", "get-content"),
    ("cd", "set-location"),
    ("chdir", "set-location"),
    ("sl", "set-location"),
    ("clc", "clear-content"),
    ("clear", "clear-host"),
    ("cls", "clear-host"),
    ("clp", "clear-itemproperty"),
    ("compare", "compare-object"),
    ("diff", "compare-object"),
    ("copy", "copy-item"),
    ("cp", "copy-item"),
    ("cpi", "copy-item"),
    ("curl", "invoke-webrequest"),
    ("wget", "invoke-webrequest"),
    ("iwr", "invoke-webrequest"),
    ("irm", "invoke-restmethod"),
    ("del", "remove-item"),
    ("erase", "remove-item"),
    ("rd", "remove-item"),
    ("ri", "remove-item"),
    ("rm", "remove-item"),
    ("rmdir", "remove-item"),
    ("dir", "get-childitem"),
    ("gci", "get-childitem"),
    ("ls", "get-childitem"),
    ("echo", "write-output"),
    ("write", "write-output"),
    ("epcsv", "export-csv"),
    ("fl", "format-list"),
    ("ft", "format-table"),
    ("fw", "format-wide"),
    ("fc", "format-custom"),
    ("gcb", "get-clipboard"),
    ("gcm", "get-command"),
    ("gcim", "get-ciminstance"),
    ("gdr", "get-psdrive"),
    ("ghy", "get-history"),
    ("h", "get-history"),
    ("history", "get-history"),
    ("gi", "get-item"),
    ("gin", "get-computerinfo"),
    ("gjb", "get-job"),
    ("gl", "get-location"),
    ("pwd", "get-location"),
    ("gm", "get-member"),
    ("gmo", "get-module"),
    ("gp", "get-itemproperty"),
    ("gpv", "get-itempropertyvalue"),
    ("gps", "get-process"),
    ("ps", "get-process"),
    ("group", "group-object"),
    ("gsv", "get-service"),
    ("gtz", "get-timezone"),
    ("gu", "get-unique"),
    ("gv", "get-variable"),
    ("gwmi", "get-wmiobject"),
    ("icm", "invoke-command"),
    ("iex", "invoke-expression"),
    ("ii", "invoke-item"),
    ("ipcsv", "import-csv"),
    ("ipmo", "import-module"),
    ("kill", "stop-process"),
    ("spps", "stop-process"),
    ("measure", "measure-object"),
    ("mi", "move-item"),
    ("move", "move-item"),
    ("mv", "move-item"),
    ("mkdir", "new-item"),
    ("md", "new-item"),
    ("ni", "new-item"),
    ("nal", "new-alias"),
    ("sal", "set-alias"),
    ("nv", "new-variable"),
    ("ogv", "out-gridview"),
    ("oh", "out-host"),
    ("lp", "out-printer"),
    ("popd", "pop-location"),
    ("pushd", "push-location"),
    ("ren", "rename-item"),
    ("rni", "rename-item"),
    ("rp", "remove-itemproperty"),
    ("rv", "remove-variable"),
    ("rvpa", "resolve-path"),
    ("sajb", "start-job"),
    ("saps", "start-process"),
    ("start", "start-process"),
    ("sasv", "start-service"),
    ("spsv", "stop-service"),
    ("sc", "set-content"),
    ("scb", "set-clipboard"),
    ("select", "select-object"),
    ("set", "set-variable"),
    ("sv", "set-variable"),
    ("si", "set-item"),
    ("sleep", "start-sleep"),
    ("sls", "select-string"),
    ("sort", "sort-object"),
    ("sp", "set-itemproperty"),
    ("tee", "tee-object"),
    ("man", "get-help"),
    ("help", "get-help"),
    ("iwmi", "invoke-wmimethod"),
    ("swmi", "set-wmiinstance"),
    ("rwmi", "remove-wmiobject"),
];

const LOOK: &[&str] = &[
    "compare-object",
    "convert-path",
    "convertfrom-csv",
    "convertfrom-json",
    "convertfrom-stringdata",
    "convertto-csv",
    "convertto-html",
    "convertto-json",
    "convertto-xml",
    "format-custom",
    "format-list",
    "format-table",
    "format-wide",
    "format-hex",
    "clear-host",
    "group-object",
    "import-csv",
    "join-path",
    "split-path",
    "measure-command",
    "measure-object",
    "out-null",
    "out-string",
    "out-host",
    "out-default",
    "pop-location",
    "push-location",
    "set-location",
    "read-host",
    "resolve-path",
    "resolve-dnsname",
    "select-object",
    "select-string",
    "select-xml",
    "sort-object",
    "start-sleep",
    "test-connection",
    "test-netconnection",
    "test-path",
    "where-object",
    "write-debug",
    "write-error",
    "write-host",
    "write-information",
    "write-output",
    "write-progress",
    "write-verbose",
    "write-warning",
    "set-strictmode",
    "new-timespan",
    "new-guid",
    "wait-process",
    "wait-event",
    "search-adaccount",
    "find-module",
    "find-package",
    "find-script",
    "show-markdown",
    "test-json",
    "tnc",
    // Get-…
    "get-acl",
    "get-alias",
    "get-appxpackage",
    "get-authenticodesignature",
    "get-bitlockervolume",
    "get-childitem",
    "get-cimclass",
    "get-ciminstance",
    "get-cimassociatedinstance",
    "get-command",
    "get-computerinfo",
    "get-content",
    "get-counter",
    "get-culture",
    "get-uiculture",
    "get-date",
    "get-dnsclient",
    "get-dnsclientcache",
    "get-dnsclientserveraddress",
    "get-disk",
    "get-event",
    "get-eventlog",
    "get-filehash",
    "get-help",
    "get-history",
    "get-host",
    "get-hotfix",
    "get-item",
    "get-itemproperty",
    "get-itempropertyvalue",
    "get-job",
    "get-localgroup",
    "get-localgroupmember",
    "get-localuser",
    "get-location",
    "get-member",
    "get-module",
    "get-mpcomputerstatus",
    "get-mppreference",
    "get-mpthreatdetection",
    "get-netadapter",
    "get-netadapterstatistics",
    "get-netadapteradvancedproperty",
    "get-netconnectionprofile",
    "get-netfirewallprofile",
    "get-netfirewallrule",
    "get-netipaddress",
    "get-netipconfiguration",
    "gip",
    "get-netipinterface",
    "get-netneighbor",
    "get-netroute",
    "get-nettcpconnection",
    "get-netudpendpoint",
    "get-package",
    "get-partition",
    "get-physicaldisk",
    "get-pnpdevice",
    "get-pnpdeviceproperty",
    "get-printer",
    "get-printjob",
    "get-printerdriver",
    "get-process",
    "get-psdrive",
    "get-psprovider",
    "get-random",
    "get-scheduledtask",
    "get-scheduledtaskinfo",
    "get-service",
    "get-smbshare",
    "get-smbconnection",
    "get-smbmapping",
    "get-startapps",
    "get-storagereliabilitycounter",
    "get-storagejob",
    "get-timezone",
    "get-unique",
    "get-variable",
    "get-volume",
    "get-windowsoptionalfeature",
    "get-winevent",
    "get-winuserlanguagelist",
    "get-wmiobject",
    "get-tpm",
    "get-executionpolicy",
    "get-windowsupdatelog",
    "get-error",
    "get-installedmodule",
    "get-processmitigation",
    "get-uptime",
];

const DANGER: &[&str] = &[
    "add-type",
    "add-computer",
    "add-localgroupmember",
    "add-pssnapin",
    "invoke-expression",
    "invoke-command",
    "import-pssession",
    "set-alias",
    "new-alias",
    "import-alias",
    "new-service",
    "set-service",
    "new-scheduledtask",
    "set-scheduledtask",
    "new-localuser",
    "set-localuser",
    "new-netfirewallrule",
    "set-netfirewallrule",
    "new-netipaddress",
    "set-netipaddress",
    "set-netipinterface",
    "new-netroute",
    "set-netroute",
    "set-dnsclientserveraddress",
    "set-netadapter",
    "rename-netadapter",
    "rename-computer",
    "set-executionpolicy",
    "set-acl",
    "set-authenticodesignature",
    "set-ciminstance",
    "set-wmiinstance",
    "new-ciminstance",
    "new-cimsession",
    "new-pssession",
    "new-psdrive",
    "new-smbshare",
    "new-smbmapping",
    "new-partition",
    "set-partition",
    "set-disk",
    "set-volume",
    "resize-partition",
    "get-credential",
    "start-job",
    "start-service",
    "out-printer",
    "new-event",
    "restore-computer",
    "update-help",
    "convertfrom-securestring",
    "export-certificate",
    "import-certificate",
    "import-pfxcertificate",
    "export-pfxcertificate",
    "set-psreadlineoption",
    "set-date",
    "set-timezone",
    "set-psrepository",
    "set-pssessionconfiguration",
    "set-psbreakpoint",
    "set-pnpdevice",
    "optimize-volume",
    "repair-volume",
    "export-psession",
    "publish-module",
    "publish-script",
    "set-tracesource",
];
/// The first half of a name that deletes, stops, sends or opens up something.
const DANGER_VERBS: &[&str] = &[
    "remove",
    "clear",
    "stop",
    "restart",
    "disable",
    "enable",
    "uninstall",
    "reset",
    "unregister",
    "suspend",
    "resume",
    "send",
    "invoke",
    "enter",
    "connect",
    "disconnect",
    "register",
    "revoke",
    "grant",
    "block",
    "unblock",
    "dismount",
    "debug",
    "lock",
    "unlock",
    "protect",
    "unprotect",
    "hide",
    "receive",
];

/// The rest of it is judged as the same program elsewhere (`super::simple`).
const SAME: &[&str] = &[
    "git", "yt-dlp", "npm", "pip", "pip3", "cargo", "node", "python", "python3", "jq", "rg",
    "ping", "nslookup", "whoami", "wget", "ruby", "perl", "php", "ssh", "scp", "sftp", "ftp",
    "telnet", "sqlite3",
];

/// `[type]::member`. A type may also be a cast; `*`: every member.
pub(super) const TYPES: &[(&str, &[&str])] = &[
    ("math", &["*"]),
    ("datetime", &["*"]),
    ("datetimeoffset", &["*"]),
    ("timespan", &["*"]),
    ("char", &["*"]),
    ("string", &["*"]),
    ("guid", &["*"]),
    ("convert", &["*"]),
    ("bitconverter", &["*"]),
    ("int", &["*"]),
    ("int32", &["*"]),
    ("int64", &["*"]),
    ("long", &["*"]),
    ("uint32", &["*"]),
    ("uint64", &["*"]),
    ("double", &["*"]),
    ("float", &["*"]),
    ("single", &["*"]),
    ("decimal", &["*"]),
    ("byte", &["*"]),
    ("bool", &["*"]),
    ("version", &["*"]),
    ("uri", &["*"]),
    ("regex", &["*"]),
    ("text.regularexpressions.regex", &["*"]),
    ("text.regularexpressions.regexoptions", &["*"]),
    ("text.encoding", &["*"]),
    ("stringsplitoptions", &["*"]),
    ("stringcomparison", &["*"]),
    ("globalization.cultureinfo", &["*"]),
    ("cultureinfo", &["*"]),
    ("dayofweek", &["*"]),
    ("dbnull", &["*"]),
    ("io.path", &["*"]),
    ("net.webutility", &["*"]),
    ("web.httputility", &["*"]),
    ("net.dns", &["*"]),
    ("net.ipaddress", &["*"]),
    ("net.networkinformation.networkinterface", &["*"]),
    ("net.networkinformation.ipglobalproperties", &["*"]),
    ("net.securityprotocoltype", &["*"]),
    ("net.servicepointmanager", &["securityprotocol"]),
    ("windows.forms.screen", &["*"]),
    ("windows.forms.systeminformation", &["*"]),
    ("security.principal.windowsbuiltinrole", &["*"]),
    ("security.principal.windowsprincipal", &[]),
    ("security.principal.windowsidentity", &["getcurrent"]),
    ("runtime.interopservices.runtimeinformation", &["*"]),
    ("management.automation.psserializer", &["serialize"]),
    (
        "console",
        &[
            "outputencoding",
            "inputencoding",
            "writeline",
            "write",
            "out",
            "windowwidth",
            "bufferwidth",
            "beep",
        ],
    ),
    (
        "environment",
        &[
            "getfolderpath",
            "getenvironmentvariable",
            "getenvironmentvariables",
            "machinename",
            "username",
            "userdomainname",
            "osversion",
            "is64bitoperatingsystem",
            "is64bitprocess",
            "processorcount",
            "newline",
            "tickcount",
            "tickcount64",
            "currentdirectory",
            "systemdirectory",
            "version",
            "getlogicaldrives",
            "userprofile",
            "getcommandlineargs",
            "expandenvironmentvariables",
        ],
    ),
    ("environment+specialfolder", &["*"]),
    (
        "io.file",
        &[
            "exists",
            "readalltext",
            "readalllines",
            "readlines",
            "readallbytes",
            "getlastwritetime",
            "getcreationtime",
            "getlastaccesstime",
            "getattributes",
        ],
    ),
    (
        "io.directory",
        &[
            "exists",
            "getfiles",
            "getdirectories",
            "getfilesystementries",
            "enumeratefiles",
            "enumeratedirectories",
            "enumeratefilesystementries",
            "getlastwritetime",
            "getcreationtime",
            "getparent",
            "getcurrentdirectory",
        ],
    ),
    ("io.driveinfo", &["getdrives"]),
    (
        "diagnostics.process",
        &[
            "getprocesses",
            "getprocessesbyname",
            "getprocessbyid",
            "getcurrentprocess",
        ],
    ),
    ("diagnostics.stopwatch", &["startnew", "gettimestamp"]),
    ("diagnostics.fileversioninfo", &["getversioninfo"]),
];
const CASTS: &[&str] = &[
    "object",
    "array",
    "hashtable",
    "ordered",
    "pscustomobject",
    "psobject",
    "xml",
    "switch",
    "void",
    "collections.arraylist",
    "collections.generic.list",
    "collections.generic.dictionary",
    "collections.generic.hashset",
    "io.fileinfo",
    "io.directoryinfo",
    "net.mail.mailaddress",
    "nullable",
];

pub(super) fn cast_is_plain(t: &str) -> bool {
    // `catch [IO.IOException]` names a kind of mistake.
    t.ends_with("exception") || CASTS.contains(&t)
}

pub(super) fn static_member(t: &str, m: &str) -> Kind {
    let ok = TYPES
        .iter()
        .any(|(n, ms)| *n == t && (ms.contains(&"*") || ms.contains(&m)));
    when(ok, Look, Danger)
}

/// `$x.name(args)`
pub(super) fn method(name: &str, args: &str) -> Kind {
    const READS: &[&str] = &[
        "tostring",
        "substring",
        "split",
        "trim",
        "trimstart",
        "trimend",
        "replace",
        "tolower",
        "toupper",
        "tolowerinvariant",
        "toupperinvariant",
        "contains",
        "startswith",
        "endswith",
        "indexof",
        "lastindexof",
        "padleft",
        "padright",
        "adddays",
        "addhours",
        "addminutes",
        "addseconds",
        "addmilliseconds",
        "addmonths",
        "addyears",
        "subtract",
        "tolocaltime",
        "touniversaltime",
        "toshortdatestring",
        "toshorttimestring",
        "tolongdatestring",
        "tofiletime",
        "gettype",
        "equals",
        "compareto",
        "gethashcode",
        "getenumerator",
        "containskey",
        "containsvalue",
        "tochararray",
        "insert",
        "getbytes",
        "getstring",
        "getchars",
        "match",
        "matches",
        "ismatch",
        "getfiles",
        "getdirectories",
        "namespace",
        "parsename",
        "getdetailsof",
        "getowner",
        "getownersid",
        "downloadstring",
        "downloaddata",
        "isinrole",
        "getipproperties",
        "getphysicaladdress",
        "getipv4statistics",
        "getactivetcpconnections",
        "getactivetcplisteners",
        "tolist",
        "toarray",
        "getlength",
        "getvalue",
        "getsubkeynames",
        "getvaluenames",
        "selectnodes",
        "selectsinglenode",
        "getattribute",
        "getelementsbytagname",
        "nextdouble",
        "next",
        "peek",
        "readtoend",
        "readline",
        "windows",
        "specialfolders",
        "expandenvironmentstrings",
        "regread",
        "getfolder",
        "getfile",
        "fileexists",
        "folderexists",
        "getdrive",
        "getvoices",
        "getlocalizedstring",
        "items",
        "item",
        "totitlecase",
        "clone",
    ];
    const SHOWS: &[&str] = &[
        "speak",
        "popup",
        "minimizeall",
        "undominimizeall",
        "toggledesktop",
        "appactivate",
        "play",
    ];
    match name {
        // With a block it is a loop; with a name it calls that member on each.
        "foreach" | "where" => when(args.trim_start().starts_with('{'), Look, Danger),
        // The media and volume keys: [char]173 to 179.
        "sendkeys" => {
            let a: String = args.chars().filter(|c| !c.is_whitespace()).collect();
            let key = a.to_lowercase();
            let n = key
                .strip_prefix("[char]")
                .and_then(|n| n.parse::<u32>().ok());
            when(n.is_some_and(|n| (173..=179).contains(&n)), Show, Change)
        }
        "add" | "addrange" | "sort" | "reverse" | "save" | "open" | "downloadfile"
        | "createshortcut" | "regwrite" => Change,
        _ if READS.contains(&name) => Look,
        _ if SHOWS.contains(&name) => Show,
        _ => Danger,
    }
}

/// The program or command a name means, in lowercase, and whether that is certain: `C:\a\ping.exe` may be anything.
pub(super) fn program(name: &str) -> (String, bool) {
    let n = name.to_lowercase().replace('/', "\\");
    let (dir, base) = n.rsplit_once('\\').unwrap_or(("", &n));
    // `Microsoft.PowerShell.Management\Get-Item`: a module's own command.
    let module = dir.starts_with("microsoft.powershell.") && !dir.contains('\\');
    let known = dir.is_empty()
        || module
        || [
            "c:\\windows",
            "c:\\windows\\system32",
            "$env:systemroot\\system32",
            "$env:windir\\system32",
        ]
        .contains(&dir);
    if let Some(exe) = base
        .strip_suffix(".exe")
        .or_else(|| base.strip_suffix(".com"))
    {
        // The program itself, not PowerShell's word of the same name.
        let own = [
            "curl", "wget", "sort", "where", "sc", "fc", "diff", "kill", "start", "tee",
        ];
        let e = if own.contains(&exe) {
            format!("{exe}.exe")
        } else {
            exe.to_string()
        };
        return (e, known);
    }
    if dir.is_empty() || module {
        if let Some((_, full)) = ALIASES.iter().find(|(a, _)| *a == base) {
            return (full.to_string(), true);
        }
    }
    (base.to_string(), known)
}

/// Is this argument the parameter `full`, or short for it (`-Rec`), as PowerShell allows?
fn is_param(a: &str, full: &str) -> bool {
    a.strip_prefix('-').is_some_and(|p| {
        let p = p.split(':').next().unwrap_or("").to_lowercase();
        !p.is_empty() && full.starts_with(&p)
    })
}

/// The value given to a parameter: `-Path x`, `-Path:x`.
fn param<'a>(a: &[&'a str], full: &str) -> Option<&'a str> {
    let i = a.iter().position(|x| is_param(x, full))?;
    match a[i].split_once(':') {
        Some((_, v)) if !v.is_empty() => Some(v),
        _ => a.get(i + 1).copied(),
    }
}

/// Passwords and keys, however the path is written; and a network share, which is sent the person's sign-in.
fn touches(w: &str) -> Option<Kind> {
    let p = w.to_lowercase().replace('/', "\\");
    let never = [
        "config\\sam",
        "config\\security",
        "config\\system",
        "hklm:\\sam",
        "hklm\\sam",
        "hklm:\\security",
        "hklm\\security",
        "hkey_local_machine\\sam",
        "hkey_local_machine\\security",
        "ntds.dit",
        "\\microsoft\\credentials",
        "\\microsoft\\protect",
        "\\microsoft\\vault",
        "lsass",
    ];
    if never.iter().any(|x| p.contains(x)) || (p.contains(".ssh\\id_") && !p.ends_with(".pub")) {
        return Some(Never);
    }
    let asks = [
        "\\login data",
        "\\cookies",
        ".aws\\credentials",
        "\\.netrc",
        "key4.db",
        "logins.json",
        "\\.gnupg",
        "function:",
        "alias:",
        "\\currentversion\\run",
        "\\start menu\\programs\\startup",
        "$profile",
    ];
    // A whole address stands in one word: `https://…` is `https:\\…` by now.
    (p.starts_with("\\\\") || p.starts_with("file:") || asks.iter().any(|x| p.contains(x)))
        .then_some(Danger)
}

/// Opening it: a page, a folder, a document. A program is started, which is more; a share or an unknown thing too.
fn opens(t: &str) -> Kind {
    let l = t.to_lowercase();
    if l.starts_with("http://") || l.starts_with("https://") {
        return Show;
    }
    let schemes = [
        "ms-settings:",
        "ms-screenclip:",
        "ms-photos:",
        "ms-windows-store:",
        "ms-clock:",
        "spotify:",
        "microsoft-edge:http",
        "bingmaps:",
        "outlookcal:",
        "calculator:",
        "microsoft.windows.camera:",
        "shell:mypicturesfolder",
        "shell:downloads",
        "shell:recyclebinfolder",
        "shell:appsfolder\\",
    ];
    if schemes.iter().any(|s| l.starts_with(s)) {
        return Show;
    }
    let (p, sure) = program(t);
    if sure && APPS.contains(&p.as_str()) {
        return Show;
    }
    let shown = [
        ".txt", ".pdf", ".md", ".csv", ".log", ".jpg", ".jpeg", ".png", ".gif", ".webp", ".heic",
        ".bmp", ".svg", ".mp4", ".mkv", ".mov", ".avi", ".webm", ".mp3", ".wav", ".flac", ".m4a",
        ".docx", ".xlsx", ".pptx", ".doc", ".xls", ".ppt", ".odt", ".epub", ".json", ".xml",
    ];
    // A folder: a path whose last part has no dot. Names known only at run time could be a program.
    let last = l.rsplit(['\\', '/']).next().unwrap_or("");
    let folder = ["$home", "$env:userprofile"].contains(&l.as_str())
        || (l.contains(['\\', '/']) || l == ".")
            && (last == "." || !last.contains('.'))
            && !last.contains(['$', RUNTIME]);
    when(shown.iter().any(|e| l.ends_with(e)) || folder, Show, Change)
}

const APPS: &[&str] = &[
    "chrome",
    "msedge",
    "firefox",
    "brave",
    "notepad",
    "calc",
    "mspaint",
    "explorer",
    "vlc",
    "spotify",
    "winword",
    "excel",
    "powerpnt",
    "outlook",
    "code",
    "snippingtool",
    "taskmgr",
    "wmplayer",
    "control",
    "charmap",
    "magnify",
    "osk",
];

/// An app with what it is given to open.
fn app(p: &str, a: &[&str]) -> Kind {
    if p == "control" {
        return when(a.is_empty(), Show, Change);
    }
    a.iter()
        .map(|x| {
            let l = x.to_lowercase();
            let harmless = [
                "--new-window",
                "--new-tab",
                "--incognito",
                "--inprivate",
                "-private-window",
                "--private-window",
                "--fullscreen",
                "--start-fullscreen",
                "--start-maximized",
                "-new-window",
                "-new-tab",
                "--kiosk",
                "/select",
            ];
            if filled_in(&[x]) == Change {
                return Change; // an address, or `--load-extension=…`
            }
            if l.starts_with('-') || l.starts_with("/select") {
                return when(
                    harmless.contains(&l.as_str()) || l.starts_with("--app=http"),
                    Show,
                    Change,
                );
            }
            if p == "explorer" || l.contains(':') {
                return opens(x);
            }
            Show
        })
        .max()
        .unwrap_or(Show)
}

const WHOLE: &[&str] = &[
    "c:",
    "c:\\",
    "\\",
    "c:\\windows",
    "c:\\users",
    "c:\\program files",
    "c:\\program files (x86)",
    "~",
    "$home",
    "$env:userprofile",
    "$env:systemdrive",
    "$env:systemdrive\\",
    "$env:systemroot",
    "$env:windir",
    "d:",
    "d:\\",
];

pub(super) fn command(words: &[String], depth: usize) -> Kind {
    let Some((name, rest)) = words.split_first() else {
        return Look;
    };
    if name == "{}" {
        return Look; // `& { … }`: what is inside was judged
    }
    let (p, sure) = program(name);
    let sees_run = ["$env:systemroot", "$env:windir"]
        .iter()
        .any(|d| name.to_lowercase().starts_with(d));
    if name.contains(RUNTIME)
        || (name.contains('$') && !sees_run)
        || name.contains(['*', '['])
        || depth > MAX_DEPTH
    {
        return Danger; // which program it is, is only known when it runs
    }
    let a: Vec<&str> = rest.iter().map(String::as_str).collect();
    let said = when(sure, Look, Change);
    let touched = a.iter().filter_map(|w| touches(w)).max().unwrap_or(Look);
    let started = touches(name).unwrap_or(Look);
    let may = when(OPTIONS.contains(&p.as_str()), filled_in(&a), Look);
    judge_one(&p, &a, depth)
        .max(said)
        .max(touched)
        .max(started)
        .max(may)
}

/// Programs that only look, but for some options: a value filled in may be one of those.
const OPTIONS: &[&str] = &[
    "arp",
    "attrib",
    "driverquery",
    "dxdiag",
    "getmac",
    "gpresult",
    "msinfo32",
    "netsh",
    "query",
    "quser",
    "rg",
    "sort.exe",
    "systeminfo",
    "tasklist",
];

/// A program takes an option from a variable too: `$x = '-Tfile'; curl.exe $x`. (PowerShell's own commands never do.)
fn filled_in(a: &[&str]) -> Kind {
    let open = |x: &&str| {
        x.starts_with(RUNTIME) || (x.starts_with('$') && !x.to_lowercase().starts_with("$env:"))
    };
    when(a.iter().any(open), Change, Look)
}

fn judge_one(p: &str, a: &[&str], depth: usize) -> Kind {
    let asks_version = a.len() == 1 && ["--version", "--help"].contains(&a[0]);
    if asks_version && !p.contains('-') && !DANGER.contains(&p) && simple(&[p], depth) != Danger {
        return Look;
    }
    let has = |f: &str| a.iter().any(|x| is_param(x, f));
    let all = a.join(" ").to_lowercase();
    let first = a.first().map(|x| x.to_lowercase()).unwrap_or_default();
    let first = first.trim_start_matches(['/', '-']);
    let slash = |o: &[&str]| {
        a.iter()
            .any(|x| o.contains(&x.to_lowercase().trim_start_matches(['/', '-'])))
    };
    if LOOK.contains(&p) {
        // `Get-Service -ComputerName`: another computer, with the person's sign-in.
        let far =
            has("computername") && !["test-connection", "test-netconnection", "tnc"].contains(&p);
        let as_other = a.iter().any(|x| x.len() > 2 && is_param(x, "credential"));
        return when(far || as_other, Danger, Look);
    }
    match p {
        "foreach-object" => {
            // `% Name` reads a property, `% Delete` calls a method: only a block, or a name that surely reads.
            let plain = [
                "name",
                "fullname",
                "basename",
                "extension",
                "length",
                "id",
                "count",
                "line",
                "path",
                "ipaddress",
                "displayname",
                "value",
                "key",
                "definition",
                "directoryname",
                "processname",
                "caption",
                "tostring",
                "trim",
                "status",
                "version",
                "links",
                "href",
                "title",
                "innertext",
                "content",
                "message",
            ];
            let options = ["begin", "process", "end", "membername"];
            let ok = a.iter().all(|x| {
                *x == "{}"
                    || plain.contains(&x.to_lowercase().as_str())
                    || options.iter().any(|o| is_param(x, o))
            });
            when(ok, Look, Danger)
        }
        "out-file" | "set-content" | "add-content" | "export-csv" | "tee-object"
        | "export-clixml" | "start-transcript" => {
            let to = param(a, "filepath")
                .or_else(|| param(a, "literalpath"))
                .or_else(|| param(a, "path"))
                .or_else(|| a.iter().find(|x| !x.starts_with('-')).copied());
            let named = p == "tee-object" && has("variable");
            when(named || to.is_some_and(scratch), Look, Change)
        }
        "invoke-webrequest" | "invoke-restmethod" => {
            let sends = [
                "body",
                "infile",
                "usedefaultcredentials",
                "credential",
                "certificate",
                "form",
                "proxycredential",
            ];
            let how = param(a, "method").unwrap_or("get").to_lowercase();
            // Something read on this computer, carried out in the address itself.
            let leaks = a.iter().any(|x| x.contains(RUNTIME) && x.contains("://"));
            let known = [
                "uri",
                "usebasicparsing",
                "method",
                "headers",
                "useragent",
                "timeoutsec",
                "maximumredirection",
                "contenttype",
                "websession",
                "sessionvariable",
                "passthru",
                "outfile",
                "erroraction",
                "errorvariable",
                "disablekeepalive",
            ];
            let odd = a
                .iter()
                .any(|x| x.starts_with('-') && !known.iter().any(|k| is_param(x, k)));
            if !["get", "head"].contains(&how.as_str())
                || a.iter().any(|x| {
                    sends.iter().any(|s| is_param(x, s)) && !known.iter().any(|k| is_param(x, k))
                })
            {
                return Danger;
            }
            when(
                leaks || odd || param(a, "outfile").is_some_and(|t| !scratch(t)),
                Change,
                Look,
            )
        }
        "start-process" | "invoke-item" => {
            if a.iter().any(|x| {
                is_param(x, "verb") || is_param(x, "credential") || is_param(x, "loaduserprofile")
            }) {
                return Danger;
            }
            let options = [
                "filepath",
                "argumentlist",
                "windowstyle",
                "passthru",
                "wait",
                "nonewwindow",
                "path",
                "workingdirectory",
                "literalpath",
                "redirectstandardoutput",
                "redirectstandarderror",
                "redirectstandardinput",
            ];
            if [
                "redirectstandardoutput",
                "redirectstandarderror",
                "redirectstandardinput",
            ]
            .iter()
            .any(|r| a.iter().any(|x| x.len() > 4 && is_param(x, r)))
            {
                return Change;
            }
            // The words that are no options, nor an option's value (window style, folder to start in).
            let mut rest = Vec::new();
            let mut i = 0;
            while i < a.len() {
                if a[i].starts_with('-')
                    && options.iter().any(|o| is_param(a[i], o))
                    && !a[i].starts_with("--")
                {
                    if let Some((_, v)) = a[i].split_once(':') {
                        rest.push(v);
                    } else if is_param(a[i], "windowstyle") || is_param(a[i], "workingdirectory") {
                        i += 1;
                    }
                } else {
                    rest.push(a[i]);
                }
                i += 1;
            }
            let Some((what, with)) = rest.split_first() else {
                return Change;
            };
            if with.is_empty() {
                return opens(what).max(touches(what).unwrap_or(Look));
            }
            if what.contains(['$', RUNTIME]) {
                return Danger;
            }
            // Its arguments come as one text or several: judged both ways.
            let split: Vec<String> = std::iter::once(what.to_string())
                .chain(
                    with.iter()
                        .flat_map(|w| w.split_whitespace().map(str::to_string)),
                )
                .collect();
            let whole: Vec<String> = rest.iter().map(|s| s.to_string()).collect();
            command(&split, depth + 1)
                .max(command(&whole, depth + 1))
                .max(Show)
        }
        _ if APPS.contains(&p) => app(p, a),
        "out-gridview" => Show,
        "remove-variable" | "clear-variable" | "stop-transcript" => Look,
        "new-variable" | "set-variable" => when(
            all.contains("preference") || all.contains("defaultparameter"),
            Danger,
            when(
                all.contains(RUNTIME) || first.starts_with('$'),
                Change,
                Look,
            ),
        ),
        "remove-item" => {
            let whole = a.iter().any(|x| {
                let t = x.to_lowercase().replace('/', "\\");
                let t = t.trim_end_matches('*');
                WHOLE.contains(&t) || (t.len() > 3 && WHOLE.contains(&t.trim_end_matches('\\')))
            });
            when(
                whole && (has("recurse") || all.contains('*')),
                Never,
                Danger,
            )
        }
        "format-volume"
        | "clear-disk"
        | "initialize-disk"
        | "remove-partition"
        | "disable-bitlocker"
        | "reset-physicaldisk"
        | "set-mppreference"
        | "add-mppreference"
        | "remove-mppreference"
        | "disable-computerrestore" => Never,
        "set-netfirewallprofile" => when(has("enabled"), Never, Danger),
        "set-itemproperty" | "new-itemproperty" | "new-item" | "set-item" => {
            let l = all.replace('/', "\\");
            when(
                l.contains("windows defender") || l.contains("\\policies\\system"),
                Never,
                Change,
            )
        }
        "import-module" => when(
            a.iter().all(|x| {
                x.chars()
                    .all(|c| c.is_ascii_alphanumeric() || "-.".contains(c))
            }) && !all.ends_with(".psm1"),
            Look,
            Danger,
        ),
        "new-object" => {
            let what = param(a, "comobject").or_else(|| param(a, "typename"));
            let what = what.or_else(|| a.iter().find(|x| !x.starts_with('-')).copied());
            let t = what.unwrap_or("").to_lowercase();
            let t = t.trim_start_matches("system.");
            let plain = [
                "wscript.shell",
                "shell.application",
                "sapi.spvoice",
                "scripting.filesystemobject",
                "wmplayer.ocx",
                "net.webclient",
                "random",
                "timespan",
                "datetime",
                "psobject",
                "object",
                "text.stringbuilder",
                "media.soundplayer",
                "collections.arraylist",
                "security.principal.windowsprincipal",
                "speech.synthesis.speechsynthesizer",
                "io.driveinfo",
                "microsoft.update.session",
            ];
            when(plain.contains(&t) || cast_is_plain(t), Look, Change)
        }
        // ---- programs
        "powershell" | "pwsh" => {
            let mut i = 0;
            while let Some(x) = a.get(i) {
                let l = x.to_lowercase();
                if ["-noprofile", "-nop", "-noninteractive", "-nologo", "-noni"]
                    .contains(&l.as_str())
                {
                    i += 1;
                    continue;
                }
                let c = is_param(x, "command") && !l.starts_with("-config");
                let text = a.get(if c { i + 1 } else { i }..).unwrap_or(&[]).join(" ");
                // A `$` was filled in before it got there: what runs is not what is read here.
                if (l.starts_with('-') && !c)
                    || text.is_empty()
                    || text.contains(['$', RUNTIME])
                    || depth > MAX_DEPTH
                {
                    return Danger;
                }
                // `{ … }` was judged where it stands.
                return when(text == "{}", Look, judge(&text).kind);
            }
            Danger
        }
        "cmd" | "bash" | "wsl" | "sh" | "cscript" | "wscript" | "mshta" | "rundll32"
        | "regsvr32" | "msiexec" | "runas" | "psexec" | "bitsadmin" | "wmic" | "installutil"
        | "msbuild" | "regasm" | "forfiles" | "takeown" | "icacls" | "attrib" | "shutdown"
        | "taskkill" | "logoff" | "tsdiscon" | "dism" | "sfc" | "chkdsk" | "gpupdate"
        | "netdom" | "w32tm" | "setx" | "subst" | "at" | "reagentc" | "powercfg" | "fsutil"
        | "eventvwr" | "cmdkey" | "mofcomp" | "odbcconf" | "hh" | "conhost" => match p {
            "powercfg"
                if [
                    "l",
                    "list",
                    "getactivescheme",
                    "batteryreport",
                    "a",
                    "q",
                    "query",
                    "requests",
                    "lastwake",
                ]
                .contains(&first) =>
            {
                when(first == "batteryreport", Change, Look)
            }
            "w32tm" if all.starts_with("/query") => Look,
            "attrib" if a.iter().all(|x| !x.starts_with(['+', '-'])) => Look,
            "icacls" if a.len() == 1 => Look,
            "fsutil" if all.starts_with("volume diskfree") || all.starts_with("fsinfo") => Look,
            _ => Danger,
        },
        "diskpart" | "format" | "vaultcmd" | "manage-bde" | "cipher" | "sdelete" | "wbadmin"
        | "bcdedit" | "bootrec" => match p {
            "manage-bde" if all.starts_with("-status") => Look,
            "bcdedit" if a.is_empty() || first == "enum" => Look,
            "cipher" if a.is_empty() => Look,
            _ => Never,
        },
        "vssadmin" => when(first == "list", Look, Never),
        "certutil" => when(first == "hashfile", Look, Danger),
        "ipconfig" => when(
            a.is_empty() || ["all", "displaydns", "allcompartments"].contains(&first),
            Look,
            Danger,
        ),
        "arp" => when(slash(&["d", "s"]), Danger, Look),
        "route" => when(first == "print", Look, Danger),
        "hostname" => when(a.is_empty(), Look, Danger),
        "netsh" => {
            if all.contains("key=clear") || (all.contains("firewall") && all.contains(" off")) {
                return Never;
            }
            let reads = all.contains("show")
                && !["set", "add", "delete", "reset", "export"]
                    .iter()
                    .any(|v| slash(&[v]));
            when(reads, Look, Danger)
        }
        "net" => when(
            // `net accounts /minpwlen:0` changes the rules for everybody's passwords.
            ["view", "statistics", "time"].contains(&first) && a.len() < 3 && !all.contains("/set")
                || ["accounts", "accounts /domain"].contains(&all.as_str())
                || a.len() == 1 && ["user", "use", "start", "share", "localgroup"].contains(&first),
            Look,
            Danger,
        ),
        "sc.exe" => when(
            ["query", "queryex", "qc", "qdescription"].contains(&first),
            Look,
            Danger,
        ),
        "reg" => match first {
            "query" => Look,
            "add" => when(
                all.contains("windows defender") || all.contains("policies\\system"),
                Never,
                Change,
            ),
            _ => Danger,
        },
        "schtasks" => when(first == "query", Look, Danger),
        "auditpol" => when(first == "get", Look, Danger),
        "winget" | "choco" | "scoop" => match first {
            "list" | "search" | "show" | "info" | "version" | "outdated" | "" | "source"
                if a.len() < 2 || first != "source" =>
            {
                Look
            }
            "upgrade" if a.len() == 1 => Look,
            "uninstall" | "remove" | "settings" | "source" | "import" | "export" | "configure" => {
                Danger
            }
            _ => Change,
        },
        "curl.exe" => {
            let nul = |x: &&'_ str| x.eq_ignore_ascii_case("nul");
            let a: Vec<&str> = a
                .iter()
                .map(|x| if nul(x) { "/dev/null" } else { x })
                .collect();
            simple(&with("curl", &a), depth).max(filled_in(&a))
        }
        "wget.exe" => simple(&with("wget", a), depth).max(filled_in(a)),
        "git" | "yt-dlp" => simple(&with(p, a), depth).max(filled_in(a)),
        _ if SAME.contains(&p) => simple(&with(p, a), depth),
        "tracert" | "pathping" | "netstat" | "systeminfo" | "tasklist" | "where.exe"
        | "findstr" | "find" | "tree" | "ver" | "driverquery" | "getmac" | "quser" | "query"
        | "sort.exe" | "fc.exe" | "nbtstat" | "gpresult" | "more" | "timeout" | "pnputil"
        | "nvidia-smi" | "chcp" | "msinfo32" | "winver" | "dxdiag" => match p {
            // `/s pc`: another computer, with the person's sign-in.
            "tasklist" | "systeminfo" | "getmac" | "driverquery" => {
                let far = |x: &&str| {
                    let x = x.to_lowercase();
                    x.starts_with(['/', '-'])
                        && x[1..].starts_with('s')
                        && !["svc", "si"].contains(&&x[1..])
                };
                when(a.iter().any(far), Danger, Look)
            }
            "quser" | "query" => when(all.contains("/server"), Danger, Look),
            "pnputil" => when(
                ["enum-drivers", "enum-devices", "e"].contains(&first),
                Look,
                Danger,
            ),
            "nvidia-smi" => when(
                a.iter()
                    .all(|x| x.starts_with("--query") || x.starts_with("--format") || *x == "-L"),
                Look,
                Danger,
            ),
            "sort.exe" => {
                let to = |x: &&str| ["/o", "-o"].iter().any(|o| x.to_lowercase().starts_with(o));
                when(a.iter().any(to), Change, Look)
            }
            "gpresult" | "msinfo32" | "dxdiag" => {
                when(a.len() < 2 && !all.contains('.'), Look, Change)
            }
            _ => Look,
        },
        _ if DANGER.contains(&p) => Danger,
        "robocopy" | "robocopy.exe" => {
            when(slash(&["mir", "purge", "mov", "move"]), Danger, Change)
        }
        _ => {
            // `someprogram.exe cmd /c del x`, `docker run x sh -c …`: handed to a shell, which may do anything.
            let shells = [
                "cmd",
                "powershell",
                "pwsh",
                "wsl",
                "sh",
                "bash",
                "zsh",
                "dash",
                "ksh",
                "wscript",
                "cscript",
                "mshta",
            ];
            if a.iter().any(|x| {
                let x = x.split_whitespace().next().unwrap_or(x).to_lowercase();
                let x = x.rsplit(['/', '\\']).next().unwrap_or(&x);
                shells.contains(&x.strip_suffix(".exe").unwrap_or(x))
            }) {
                return Danger;
            }
            let verb = p.split_once('-').map(|(v, _)| v);
            when(
                verb.is_some_and(|v| DANGER_VERBS.contains(&v)),
                Danger,
                Change,
            )
        }
    }
}

fn with<'a>(p: &'a str, a: &[&'a str]) -> Vec<&'a str> {
    std::iter::once(p).chain(a.iter().copied()).collect()
}
