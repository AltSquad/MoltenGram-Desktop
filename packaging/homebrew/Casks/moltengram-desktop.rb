cask "moltengram-desktop" do
  arch arm: "arm64", intel: "x64"

  # NOTE: v7.4.4 is a pending stable release template matching Telegram/build/version
  # (currently only tag v7.4.4.1 and prerelease 'canary' exist on GitHub; livecheck
  # :github_latest skips prereleases). Replace :no_check with real SHA-256 digests
  # once the first stable macOS DMG release is published (required by `brew audit --strict`).
  version "7.4.4"
  sha256 arm:   :no_check,
         intel: :no_check

  url "https://github.com/AltSquad/MoltenGram-Desktop/releases/download/v#{version}/MoltenGram-Desktop-macos-#{arch}.#{version}.dmg"
  name "MoltenGram Desktop"
  desc "Material 3 Expressive Telegram Desktop client with plugins, badges, and audio tools"
  homepage "https://github.com/AltSquad/MoltenGram-Desktop"

  livecheck do
    url :url
    strategy :github_latest
  end

  app "MoltenGram-Desktop.app"

  zap trash: [
    "~/Library/Application Support/MoltenGram Desktop",
    "~/Library/Caches/MoltenGram Desktop",
    "~/Library/Preferences/org.moltengram.desktop.plist",
    "~/Library/Saved Application State/org.moltengram.desktop.savedState",
  ]
end
