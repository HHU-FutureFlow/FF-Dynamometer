use qbsdiff::Bsdiff;
use sha2::{Digest, Sha256};
use std::env;
use std::fs;

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() != 4 {
        eprintln!("Usage: mkpatch <old.exe> <new.exe> <out.patch>");
        std::process::exit(1);
    }
    let old = fs::read(&args[1]).expect("read old");
    let new = fs::read(&args[2]).expect("read new");
    let mut patch = Vec::new();
    Bsdiff::new(&old, &new)
        .compare(std::io::Cursor::new(&mut patch))
        .expect("bsdiff");
    fs::write(&args[3], &patch).expect("write patch");
    let sha = format!("{:x}", Sha256::digest(&patch));
    println!(
        "{{\"size\":{},\"sha256\":\"{}\",\"oldSize\":{},\"newSize\":{}}}",
        patch.len(),
        sha,
        old.len(),
        new.len()
    );
}
