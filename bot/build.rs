// vimp-bot.exe's Windows resources: application manifest (asInvoker) and VERSIONINFO. See
// packaging/winres.rs.
include!("../packaging/winres.rs");

fn main() {
    winres::embed(winres::Exe { file: "vimp-bot.exe", description: "VI:MP test bots", icon: None, gui: false });
}
