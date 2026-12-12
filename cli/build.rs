// vimp.exe's Windows resources: icon (cli/vimp.ico, resource 1: also the window's and the taskbar's, see
// cli/src/window.rs), application manifest (asInvoker) and VERSIONINFO. See packaging/winres.rs.
include!("../packaging/winres.rs");

fn main() {
    winres::embed(winres::Exe {
        file: "vimp.exe",
        description: "VI:MP launcher (server list, host, updates)",
        icon: Some("vimp.ico"),
        gui: true,
    });
}
