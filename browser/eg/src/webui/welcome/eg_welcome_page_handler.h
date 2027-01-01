// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-welcome (P2-15, eg.mojom.WelcomePageHandler):
// lists Chrome profiles, lets the user pick each profile's password CSV
// export in a native file picker, runs "Import from Chrome" through
// WelcomeImporter, and marks the first-run page done.

#ifndef CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_

#include <stdint.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "chrome/browser/eg/webui/welcome/eg_welcome_importer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/shell_dialogs/select_file_dialog.h"

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace eg::welcome {

class EgWelcomePageHandler : public eg::mojom::WelcomePageHandler,
                             public ui::SelectFileDialog::Listener {
 public:
  EgWelcomePageHandler(
      mojo::PendingReceiver<eg::mojom::WelcomePageHandler> receiver,
      mojo::PendingRemote<eg::mojom::WelcomePage> page,
      Profile* profile,
      content::WebContents* web_contents,
      std::unique_ptr<WelcomeImporter> importer);

  EgWelcomePageHandler(const EgWelcomePageHandler&) = delete;
  EgWelcomePageHandler& operator=(const EgWelcomePageHandler&) = delete;

  ~EgWelcomePageHandler() override;

  // eg::mojom::WelcomePageHandler:
  void GetChromeProfiles(GetChromeProfilesCallback callback) override;
  void ChoosePasswordsCsv(const std::string& source_id,
                          ChoosePasswordsCsvCallback callback) override;
  void ImportChromeProfiles(const std::vector<std::string>& source_ids) override;
  void FinishWelcome(bool use_online_services,
                     FinishWelcomeCallback callback) override;

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

 private:
  void OnSources(GetChromeProfilesCallback callback,
                 std::vector<ChromeSource> sources);
  void OnProgress(const std::string& source_id, uint8_t percent);
  void OnFinished(const std::string& source_id,
                  bool success,
                  const base::FilePath& profile_path);
  // The file name the page shows for `source_id` ("" when none is chosen).
  std::string CsvName(const std::string& source_id) const;

  mojo::Receiver<eg::mojom::WelcomePageHandler> receiver_;
  mojo::Remote<eg::mojom::WelcomePage> page_;
  const raw_ptr<Profile> profile_;
  const raw_ptr<content::WebContents> web_contents_;
  std::unique_ptr<WelcomeImporter> importer_;
  // Ids GetChromeProfiles() returned; the only ones the page may send back.
  std::set<std::string> known_ids_;
  // Chosen password CSV per source id. Why kept here: the path never goes to
  // the renderer, only the file name does.
  std::map<std::string, base::FilePath> csv_paths_;
  // Sources of the running import, and whether one of them failed.
  std::set<std::string> pending_;
  bool batch_failed_ = false;
  // Xenon profiles this page imported into; Done writes the services choice
  // to them too.
  std::vector<base::FilePath> imported_profiles_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
  std::string dialog_source_id_;
  ChoosePasswordsCsvCallback dialog_callback_;
  base::WeakPtrFactory<EgWelcomePageHandler> weak_factory_{this};
};

}  // namespace eg::welcome

#endif  // CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_
