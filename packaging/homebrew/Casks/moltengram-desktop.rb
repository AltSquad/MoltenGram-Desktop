cask "moltengram-desktop" do
  arch arm: "arm64", intel: "x64"

  version "7.4.4"
  sha256 arm:   :no_check,
         intel: :no_check

  url "https://github.com/MoltenSt4r/MoltenGram-Desktop/releases/download/v#{version}/MoltenGram-Desktop-macos-#{arch}.#{version}.dmg"
  name "MoltenGram Desktop"
  desc "Material 3 Expressive Telegram Desktop client with plugins, badges, and audio tools"
  homepage "https://github.com/MoltenSt4r/MoltenGram-Desktop"

  livecheck do
    url :url
    strategy :github_latest
  end

  app "MoltenGram-Desktop.app"

  zap trash: [
    "~/Library/Application Support/MoltenGram Desktop",
    "~/Library/Caches/MoltenGram Desktop",
    "~/Library/Preferences/com.moltengram.desktop.plist",
    "~/Library/Saved Application State/com.moltengram.desktop.savedState",
  ]
end
