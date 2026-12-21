use std::env;
use std::fs;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=icons/icon.ico");
    println!("cargo:rerun-if-changed=app.manifest");
    if env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("windows") {
        return;
    }
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let icon_path = manifest_dir.join("icons").join("icon.ico");
    let app_manifest = manifest_dir.join("app.manifest");
    let rc_path = out_dir.join("app.rc");
    let res_path = out_dir.join("app.res");

    let icon_esc = icon_path.display().to_string().replace('\\', "\\\\");
    let mf_esc = app_manifest.display().to_string().replace('\\', "\\\\");
    let ver = env::var("CARGO_PKG_VERSION").unwrap_or_else(|_| "1.2.0".into());
    let parts: Vec<u16> = ver
        .split('.')
        .filter_map(|p| p.parse::<u16>().ok())
        .chain(std::iter::repeat(0))
        .take(4)
        .collect();
    let ver_comma = format!("{},{},{},{}", parts[0], parts[1], parts[2], parts[3]);

    let rc = format!(
        r#"1 ICON "{icon_esc}"
1 24 "{mf_esc}"
1 VERSIONINFO
FILEVERSION {ver_comma}
PRODUCTVERSION {ver_comma}
FILEOS 0x40004
FILETYPE 0x1
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "080404b0"
    BEGIN
      VALUE "CompanyName", "HHU FutureFlow"
      VALUE "FileDescription", "FF-PowerMeter"
      VALUE "FileVersion", "{ver}"
      VALUE "ProductName", "FF-PowerMeter"
      VALUE "ProductVersion", "{ver}"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x0804, 1200
  END
END
"#
    );
    fs::write(&rc_path, rc).unwrap();

    if let Some(rc_exe) = find_rc_exe() {
        let status = Command::new(rc_exe)
            .args(["/nologo", "/fo"])
            .arg(&res_path)
            .arg(&rc_path)
            .status();
        if let Ok(st) = status {
            if st.success() {
                println!(
                    "cargo:rustc-link-arg-bin=ff-powermeter={}",
                    res_path.display()
                );
            }
        }
    }
}

fn find_rc_exe() -> Option<PathBuf> {
    if let Ok(out) = Command::new("where").arg("rc.exe").output() {
        if out.status.success() {
            let line = String::from_utf8_lossy(&out.stdout)
                .lines()
                .next()
                .map(str::trim)
                .unwrap_or("")
                .to_string();
            if !line.is_empty() && PathBuf::from(&line).is_file() {
                return Some(PathBuf::from(line));
            }
        }
    }
    let kits = PathBuf::from(r"C:\Program Files (x86)\Windows Kits\10\bin");
    if let Ok(entries) = fs::read_dir(&kits) {
        let mut versions: Vec<PathBuf> = entries
            .filter_map(|e| e.ok().map(|x| x.path()))
            .filter(|p| p.is_dir() && p.join("x64").join("rc.exe").is_file())
            .collect();
        versions.sort();
        if let Some(latest) = versions.pop() {
            return Some(latest.join("x64").join("rc.exe"));
        }
    }
    None
}
