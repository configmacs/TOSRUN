;;; tos-lint-tests.el --- Tests of lisp/tos-lint.el  -*- lexical-binding: t; -*-

;; emacs -Q --batch -l lisp/tos-lint.el -l tests/tos-lint-tests.el \
;;       -f ert-run-tests-batch-and-exit
;;
;; They need the program ./tos; it runs nothing and writes nothing.

;;; Code:

(require 'ert)
(require 'cl-lib)
(require 'dired)
(require 'project)
(require 'tos-lint)

(defvar tos-lint-tests--folder nil "The folder of the current test, with its files.")

(defmacro tos-lint-tests--with (files &rest body)
  "Do BODY in a folder with FILES, a list of (NAME . TEXT)."
  (declare (indent 1) (debug t))
  `(tos-lint-tests--call ,files (lambda () ,@body)))

(defun tos-lint-tests--call (files function)
  "Call FUNCTION in a folder with FILES; see `tos-lint-tests--with'."
  (let* ((top (file-truename (make-temp-file "tos-tests-" t)))
         (tos-lint-tests--folder (file-name-as-directory (expand-file-name "files" top)))
         (temporary-file-directory (file-name-as-directory (expand-file-name "tmp" top)))
         (default-directory tos-lint-tests--folder)
         (before (buffer-list))
         (inhibit-message t)
         (compilation-ask-about-save nil)
         (locate-dominating-stop-dir-regexp (concat "\\`" (regexp-quote (file-name-as-directory top)) "\\'"))
         (tos-lint--copies nil)
         (tos-lint--leftovers nil))
    (make-directory default-directory)
    (make-directory temporary-file-directory)
    (dolist (file files)
      (make-directory (or (file-name-directory (expand-file-name (car file))) ".") t)
      (let ((file-name-handler-alist nil))    ; .Z isn't compress(1)'s here
        (write-region (cdr file) nil (car file) nil 'silent)))
    (unwind-protect (funcall function)
      (dolist (buffer (buffer-list))
        (unless (memq buffer before)
          (with-current-buffer buffer (set-buffer-modified-p nil))
          (when-let* ((process (get-buffer-process buffer))) (delete-process process))
          (kill-buffer buffer)))
      (tos-lint-tests--reset)
      (delete-directory top t))))

(defun tos-lint-tests--reset ()
  "Give the options of the library their standard values."
  (dolist (variable '(tos-lint-program tos-lint-tree-directory tos-lint-disabled-rules
                      tos-lint-enabled-rules tos-lint-aot tos-lint-werror tos-lint-quiet
                      tos-lint-debug-index tos-lint-extra-arguments))
    (set-default variable nil)))

(defun tos-lint-tests--wait (what)
  "Wait until the function WHAT returns non-nil, and return that."
  (let ((end (+ (float-time) 20)) value)
    (while (not (or (setq value (funcall what)) (> (float-time) end)))
      (accept-process-output nil 0.02))
    (or value (error "It does not happen"))))

(defun tos-lint-tests--output (buffer)
  "Return the findings in the compilation BUFFER once it is done: (FILE LINE ID)."
  (tos-lint-tests--wait (lambda () (not (get-buffer-process buffer))))
  (with-current-buffer buffer
    (mapcar (lambda (finding) (list (car finding) (nth 1 finding) (nth 5 finding)))
            (tos-lint--findings (buffer-substring-no-properties (point-min) (point-max))))))

(defconst tos-lint-tests--bad "I64 a=1;\nU0 F()\n{\n  I64 unused;\n}\na=nothing;\n"
  "A program with a warning in line 4 and an error in line 6.")

(defconst tos-lint-tests--bad-found '(("Bad.HC" 4 "TL317") ("Bad.HC" 6 "TL418")))

;;;; Options and output

(ert-deftest tos-lint-test-options ()
  "The options that the variables stand for."
  (should-not (tos-lint--options))
  (let ((tos-lint-tree-directory "~/T") (tos-lint-disabled-rules '("TL317" "TL101" "TL317"))
        (tos-lint-enabled-rules '("TL702")) (tos-lint-aot t) (tos-lint-werror t) (tos-lint-quiet t)
        (tos-lint-debug-index t) (tos-lint-extra-arguments '("--no-tree")))
    (should (equal (tos-lint--options)
                   `("--tree" ,(expand-file-name "~/T") "--aot" "--werror" "--quiet" "--debug-index"
                     "--disable" "TL317" "--disable" "TL101" "--enable" "TL702" "--no-tree"))))
  ;; They may be set in a .dir-locals.el without a question, but for what runs or changes a program.
  (should (safe-local-variable-p 'tos-lint-disabled-rules '("TL317")))
  (should-not (safe-local-variable-p 'tos-lint-disabled-rules '(1)))
  (should (safe-local-variable-p 'tos-lint-tree-directory "/T"))
  (should-not (safe-local-variable-p 'tos-lint-program "/bin/x"))
  (should-not (safe-local-variable-p 'tos-lint-extra-arguments '("x"))))

(ert-deftest tos-lint-test-findings ()
  "What is read from the program's output."
  (let ((output "a:b/X.HC:12:7: error: 'x' is not defined: [y] [TL418 undefined-identifier]
X.HC:1:2: warning: 'i' is never used [TL317 unused-var]
X.HC:3:4: note: n [TL424 maybe-outside-define]
tos: 1 error, 1 warning, 1 note in 2 files\n"))
    (should (equal (tos-lint--findings output)
                   '(("a:b/X.HC" 12 7 :error "'x' is not defined: [y]" "TL418")
                     ("X.HC" 1 2 :warning "'i' is never used" "TL317")
                     ("X.HC" 3 4 :note "n" "TL424"))))
    (let ((tos-lint--last-summary nil))
      (should (equal (tos-lint--summary) "Nothing has been checked yet"))
      (tos-lint--note-summary output)
      (should (string-prefix-p "1 error, 1 warning, 1 note in 2 files, at " (tos-lint--summary))))))

(ert-deftest tos-lint-test-program ()
  "Where the program is looked for."
  (tos-lint-tests--with '(("lisp/x" . "") ("bin/tos" . "") ("tos" . ""))
    (let ((tos-lint--directory (expand-file-name "lisp/"))
          (exec-path (list (expand-file-name "bin/"))))
      (should-not (tos-lint--program t))
      (should-error (tos-lint--program) :type 'user-error)
      (set-file-modes "bin/tos" #o700)
      (should (equal (tos-lint--program) (expand-file-name "bin/tos")))
      (set-file-modes "tos" #o700)
      (should (equal (tos-lint--program) (expand-file-name "tos")))
      (setq-default tos-lint-program "tos")
      (should (equal (tos-lint--program) (expand-file-name "bin/tos")))
      (setq-default tos-lint-program "no-such-tos")
      (should-error (tos-lint--program) :type 'user-error))))

;;;; Rules

(ert-deftest tos-lint-test-rules ()
  "The rules, and which are on."
  (let ((rules (tos-lint--rules)))
    (should (> (length rules) 80))
    (should (equal (seq-take (tos-lint--rule "TL317") 3) '("TL317" warning "unused-var")))
    (should (equal (tos-lint--rule "unused-var") (tos-lint--rule "TL317")))
    (should-error (tos-lint--rule "TL999") :type 'user-error)
    (should (equal (mapcar #'car (seq-filter (lambda (rule) (nth 4 rule)) rules))
                   '("TL314" "TL427" "TL702")))
    (cl-flet ((on (id disabled enabled)
                (let ((tos-lint-disabled-rules disabled) (tos-lint-enabled-rules enabled))
                  (and (tos-lint--on-p (tos-lint--rule id)) t))))
      (should (on "TL317" nil nil))
      (should-not (on "TL702" nil nil))
      (should-not (on "TL317" '("TL317") nil))
      (should-not (on "TL317" '("unused-var") nil))
      (should (on "TL702" nil '("TL702")))
      ;; As the program has it: --enable comes last.
      (should (on "TL317" '("TL317") '("TL317"))))))

(ert-deftest tos-lint-test-change-rules ()
  "Rules are turned off and on for the session, the project or the user."
  (tos-lint-tests--with '((".git/x" . "") ("Src/A.HC" . "") ("B.HC" . ""))
    (let ((other (generate-new-buffer "other")) saved)
      (with-current-buffer other (setq-local tos-lint-disabled-rules '("unused-var" "TL101")))
      (tos-lint-disable-rule "TL317")
      (tos-lint-enable-rule "TL702")
      (should (equal (list tos-lint-disabled-rules tos-lint-enabled-rules) '(("TL317") ("TL702"))))
      ;; A buffer with a list of its own gets the change, and not the list.
      (should (equal (buffer-local-value 'tos-lint-disabled-rules other) '("TL101" "TL317")))
      (tos-lint-enable-rule "TL317")
      (tos-lint-disable-rule "TL702")
      (should-not (or tos-lint-disabled-rules tos-lint-enabled-rules))
      (should (equal (buffer-local-value 'tos-lint-disabled-rules other) '("TL101")))
      ;; For the project: its buffers have it at once, and those that come later.
      (with-current-buffer (find-file-noselect "Src/A.HC")
        (tos-lint-disable-rule "TL317" 'directory)
        (should (equal tos-lint-disabled-rules '("TL317"))))
      (should-not (default-value 'tos-lint-disabled-rules))
      (should (equal (with-temp-buffer (insert-file-contents ".dir-locals.el")
                                       (goto-char (point-min)) (read (current-buffer)))
                     '((nil . ((tos-lint-enabled-rules) (tos-lint-disabled-rules . ("TL317")))))))
      (should-not (find-buffer-visiting ".dir-locals.el"))
      (with-current-buffer (find-file-noselect "B.HC")
        (should (equal tos-lint-disabled-rules '("TL317"))))
      (should (equal (tos-lint--options-for default-directory) '("--disable" "TL317")))
      ;; For the user.
      (cl-letf (((symbol-function 'customize-save-variable)
                 (lambda (variable value &rest _) (push (cons variable value) saved))))
        (tos-lint-disable-rule "TL101" 'user))
      (should (equal saved '((tos-lint-enabled-rules) (tos-lint-disabled-rules . ("TL101"))))))))

(ert-deftest tos-lint-test-explain ()
  "A rule with its state, a button that changes it, and its test case."
  (tos-lint-tests--with nil
    (tos-lint-explain "unused-var")
    (with-current-buffer "*Help*"
      (should (string-match-p "\\`TL317 (warning) unused-var\n" (buffer-string)))
      (should (string-search "It is on." (buffer-string)))
      (should (string-search "U0 Case_TL317()" (buffer-string)))
      (should-not (string-search "// tos lint:" (buffer-string)))
      (goto-char (point-min))
      (search-forward "Turn it off")
      (push-button (match-beginning 0)))
    (should (equal tos-lint-disabled-rules '("TL317")))
    (with-current-buffer "*Help*"
      (should (string-search "It is off.  Turn it on" (buffer-string))))))

(ert-deftest tos-lint-test-list-rules ()
  "The list of rules: filter, change, save."
  (tos-lint-tests--with '((".git/x" . "") (".dir-locals.el" . "((nil . ((tos-lint-disabled-rules . (\"TL101\")))))"))
    (cl-flet ((state (id)
                (goto-char (point-min))
                (re-search-forward (concat "^" id " +[a-z]+ +\\([a-z]+\\)"))
                (match-string 1))
              (lines () (count-lines (point-min) (point-max))))
      (tos-lint-list-rules)
      (with-current-buffer "*tos-lint rules*"
        (should (= (lines) (length (tos-lint--rules))))
        (should (equal (list (state "TL101") (state "TL702") (state "TL317")) '("off" "off" "on")))
        (tos-lint-rules-toggle)
        (should (equal (state "TL317") "off"))
        (should (equal (tos-lint--rule-at-point) "TL317"))
        (tos-lint-rules-filter 'note)
        (should (= (lines) (seq-count (lambda (rule) (eq (nth 1 rule) 'note)) (tos-lint--rules))))
        (tos-lint-rules-filter nil)
        (should (= (lines) (length (tos-lint--rules))))
        (tos-lint-rules-save-for-directory)
        (goto-char (point-min))
        (tos-lint-explain-here))
      (should (string-search "TL101" (with-current-buffer "*Help*" (buffer-string))))
      (should (equal (default-value 'tos-lint-disabled-rules) '("TL317")))
      (with-temp-buffer
        (should (equal (tos-lint--options-for default-directory)
                       '("--disable" "TL101" "--disable" "TL317")))))))

(ert-deftest tos-lint-test-read-rule ()
  "A rule is read by its ID or its name; the default is that of a finding."
  (tos-lint-tests--with nil
    (let (seen)
      (cl-letf (((symbol-function 'completing-read)
                 (lambda (_prompt collection &rest arguments)
                   (setq seen (list collection (nth 4 arguments)
                                    (funcall (plist-get completion-extra-properties :annotation-function)
                                             "unused-var")))
                   "unused-var")))
        (with-temp-buffer
          (insert "X.HC:3:4: note: n [TL424 maybe-outside-define]\n")
          (goto-char (point-min))
          (call-interactively #'tos-lint-disable-rule)))
      (should (equal tos-lint-disabled-rules '("TL317")))
      (should (and (member "TL317" (car seen)) (member "unused-var" (car seen))))
      (should (equal (nth 1 seen) "TL424"))
      (should (string-match-p "warning +TL317" (nth 2 seen))))))

;;;; In a compilation buffer

(ert-deftest tos-lint-test-file ()
  "A file is checked: links, buttons, and once more with a rule turned off."
  (tos-lint-tests--with `(("Bad.HC" . ,tos-lint-tests--bad))
    (let ((buffer (tos-lint-file "Bad.HC")))
      (should (equal (tos-lint-tests--output buffer) tos-lint-tests--bad-found))
      (should (string-prefix-p "1 error, 1 warning, 0 notes in 1 file" (tos-lint--summary)))
      (with-current-buffer buffer
        (should (derived-mode-p 'tos-lint-compilation-mode))
        (should (string-search "TOS Lint finished, there are errors" (buffer-string)))
        (font-lock-ensure)
        (should (equal (list compilation-num-errors-found compilation-num-warnings-found) '(1 1)))
        (goto-char (point-min))
        (search-forward "[TL317 unused-var]")
        (should (equal (tos-lint--rule-at-point) "TL317"))
        (should (button-at (- (point) 3)))
        (push-button (- (point) 3))
        (should (string-search "TL317 (warning)" (with-current-buffer "*Help*" (buffer-string))))
        ;; The first link and the second one, each at its column.
        (compilation-next-error-function 1 t)
        (should (equal (buffer-file-name) (expand-file-name "Bad.HC")))
        (should (looking-at "unused;"))
        (set-buffer buffer)
        (compilation-next-error-function 1)
        (should (looking-at "nothing;")))
      (tos-lint-disable-rule "TL317")
      (with-current-buffer buffer (tos-lint-again))
      (should (equal (tos-lint-tests--output buffer) (cdr tos-lint-tests--bad-found))))))

(ert-deftest tos-lint-test-column ()
  "A tab is one column, and a file's own variables count."
  (tos-lint-tests--with '(("Tab.HC" . "// -*- tos-lint-quiet: t; tos-lint-werror: t -*-\nU0 F()\n{\n\t\tI64 unused;\n}\n"))
    (with-current-buffer (find-file-noselect "Tab.HC")
      (let ((buffer (tos-lint-file buffer-file-name)))
        (tos-lint-tests--output buffer)
        (with-current-buffer buffer
          (should (string-search "lint --werror --quiet Tab.HC" (buffer-string)))
          (should (string-search "Tab.HC:4:7: error: " (buffer-string)))
          (compilation-next-error-function 1 t)
          (should (looking-at "unused;")))))))

(ert-deftest tos-lint-test-folders ()
  "Folders, projects and marked files."
  (tos-lint-tests--with `((".git/x" . "") ("Src/Bad.HC" . ,tos-lint-tests--bad) ("Src/Good.HC" . "I64 g;\n")
                          ("Src/-Odd.HC" . "I64 a=b;\n") ("x.txt" . "x"))
    (should (equal (tos-lint-tests--output (tos-lint-directory "Src"))
                   '(("./-Odd.HC" 1 "TL418") ("./Bad.HC" 4 "TL317") ("./Bad.HC" 6 "TL418"))))
    (let ((default-directory (expand-file-name "Src/")))
      (should (equal (mapcar #'car (tos-lint-tests--output (tos-lint-project)))
                     '("./Src/-Odd.HC" "./Src/Bad.HC" "./Src/Bad.HC")))
      (with-current-buffer (dired-noselect default-directory)
        (dired-goto-file (expand-file-name "Bad.HC"))
        (dired-mark 1)
        (dired-goto-file (expand-file-name "-Odd.HC"))
        (dired-mark 1)
        (should (equal (sort (tos-lint-tests--output (tos-lint-dired-marked-files)))
                       '(("./-Odd.HC" 1 "TL418") ("Bad.HC" 4 "TL317") ("Bad.HC" 6 "TL418"))))))
    (with-current-buffer (dired-noselect default-directory)
      (dired-goto-file (expand-file-name "x.txt"))
      (dired-mark 1)
      (should-error (tos-lint-dired-marked-files) :type 'user-error))
    (should-error (tos-lint-dired-marked-files) :type 'user-error)))

(ert-deftest tos-lint-test-tree ()
  "The TempleOS of TOS, whose files are shown expanded and read-only."
  (tos-lint-tests--with nil
    (let* ((buffer (tos-lint-tree))
           (found (tos-lint-tests--output buffer))
           (one (seq-find (lambda (finding) (string-suffix-p "/Kernel/KernelA.HH.Z" (car finding))) found)))
      (should (> (length found) 100))
      (with-current-buffer buffer
        (goto-char (point-min))
        (search-forward (format "%s:%d:" (car one) (nth 1 one)))
        (forward-line 0)
        (compile-goto-error)
        (should (equal (file-name-nondirectory buffer-file-name) "KernelA.HH"))
        (should (file-in-directory-p buffer-file-name temporary-file-directory))
        (should buffer-read-only)
        (should (string-search "/disk/lite/Kernel/KernelA.HH.Z" header-line-format))
        (should (string-suffix-p "/disk/lite/Kernel/" default-directory))
        (should (= (line-number-at-pos) (nth 1 one)))
        (should (looking-at "#define"))
        (should (string-search "class CHashFun" (buffer-string)))
        (should-not (string-match-p "[\0\x1f]" (buffer-string))))
      ;; Flymake checks what it is a copy of, and so does a command.
      (with-current-buffer (seq-find (lambda (buffer) (buffer-local-value 'tos-lint--original buffer)) (buffer-list))
        (let ((here (seq-filter (lambda (finding) (equal (car finding) (car one))) found)))
          (should (equal (mapcar #'cadr (tos-lint-tests--check))
                         (mapcar (lambda (finding) (nth 2 finding)) here)))
          (should (equal (tos-lint-tests--output (call-interactively #'tos-lint-file))
                         (mapcar (lambda (finding) (cons "KernelA.HH.Z" (cdr finding))) here)))))
      ;; They are gone when Emacs is.
      (should (directory-files temporary-file-directory nil "\\`tos-lint-"))
      (tos-lint--clean-up)
      (should-not (directory-files temporary-file-directory nil "\\`tos-lint-")))))

(ert-deftest tos-lint-test-set-tree ()
  "Another TempleOS, for the session or a project."
  (tos-lint-tests--with '(("T/Kernel/KernelA.HH" . "") ("T/StartOS.HC" . "I64i union I64 {U8i u8[8];};\nI64 in_the_tree=1;\n")
                          ("A.HC" . "I64 a=in_the_tree;\n") (".git/x" . ""))
    (should (equal (tos-lint-tests--output (tos-lint-file "A.HC")) '(("A.HC" 1 "TL418"))))
    (should-error (tos-lint-set-tree ".") :type 'user-error)
    (tos-lint-set-tree "T")
    (should-not (tos-lint-tests--output (tos-lint-file "A.HC")))
    (tos-lint-set-tree "")
    (should-not tos-lint-tree-directory)
    (tos-lint-set-tree "T/" 'directory)
    (kill-local-variable 'tos-lint-tree-directory)
    (should-not tos-lint-tree-directory)
    (should-not (tos-lint-tests--output (tos-lint-file "A.HC")))
    (let ((buffer (tos-lint-tree (expand-file-name "T"))))
      (should-not (tos-lint-tests--output buffer))
      (should (string-search "in 2 files" (with-current-buffer buffer (buffer-string)))))))

(ert-deftest tos-lint-test-toggles ()
  "The commands that turn options on and off."
  (tos-lint-tests--with nil
    (tos-lint-toggle-werror)
    (should (default-value 'tos-lint-werror))
    (tos-lint-toggle-werror)
    (should-not (default-value 'tos-lint-werror))
    (tos-lint-toggle-aot 1)
    (tos-lint-toggle-aot 1)
    (tos-lint-toggle-quiet)
    (should (equal (tos-lint--options) '("--aot" "--quiet")))
    (tos-lint-toggle-aot -1)
    (should (equal (tos-lint--options) '("--quiet")))))

;;;; Flymake

(defun tos-lint-tests--diagnostics (&optional buffer)
  "Return what Flymake shows in BUFFER, once it is there: (TYPE CODE TEXT)."
  (with-current-buffer (or buffer (current-buffer))
    (tos-lint-tests--wait (lambda () (and (not tos-lint--process)
                                          (memq 'tos-lint-flymake (flymake-reporting-backends)))))
    (save-restriction
      (widen)
      (mapcar (lambda (d)
                (list (flymake-diagnostic-type d) (flymake-diagnostic-code d)
                      (buffer-substring-no-properties (flymake-diagnostic-beg d) (flymake-diagnostic-end d))))
              (sort (flymake-diagnostics) :key #'flymake-diagnostic-beg)))))

(defun tos-lint-tests--elsewhere ()
  "Return what Flymake has for other files of the folder: (FILE LINE CODE)."
  (mapcar (lambda (d)
            (list (flymake-diagnostic-buffer d) (car (flymake-diagnostic-beg d)) (flymake-diagnostic-code d)))
          (seq-remove (lambda (d) (bufferp (flymake-diagnostic-buffer d)))
                      (flymake--project-diagnostics (cons 'transient default-directory)))))

(defun tos-lint-tests--check ()
  "Check the current buffer with Flymake, and return what it shows."
  (unless tos-lint-flymake-mode (tos-lint-flymake-mode))
  (flymake-start)                       ; by itself it waits for a window
  (tos-lint-tests--diagnostics))

(ert-deftest tos-lint-test-flymake ()
  "A buffer is checked as it is, saved or not."
  (tos-lint-tests--with `(("Bad.HC" . ,tos-lint-tests--bad) ("Main.HC" . "#include \"Bad\"\nI64 b=a+more;\n"))
    (with-current-buffer (find-file-noselect "Bad.HC")
      (should (equal (tos-lint-tests--check) '((:warning "TL317" "unused") (:error "TL418" "nothing"))))
      (goto-char (point-min))
      (search-forward "nothing")
      (replace-match "a+1")
      (insert ";\n  a=other")
      (should (equal (tos-lint-tests--check) '((:warning "TL317" "unused") (:error "TL418" "other"))))
      (should (equal (tos-lint--rule-at-point) "TL418"))
      ;; In a part of the buffer, too.
      (narrow-to-region (pos-bol) (pos-eol))
      (should (equal (mapcar #'cadr (tos-lint-tests--check)) '("TL317" "TL418")))
      (widen)
      ;; Nothing is written beside the file, and nothing stays.
      (should (equal (directory-files default-directory nil "\\`[^.]\\|tos") '("Bad.HC" "Main.HC")))
      (should-not (directory-files temporary-file-directory nil "\\`[^.]"))
      ;; Another rule for the session, and all buffers are checked again.
      (tos-lint-disable-rule "TL317")
      (should (equal (progn (flymake-start) (tos-lint-tests--diagnostics)) '((:error "TL418" "other"))))
      (tos-lint-flymake-mode -1)
      (should-not flymake-mode)
      (should-not (flymake-diagnostics))
      (should-not (memq #'tos-lint-flymake flymake-diagnostic-functions)))))

(ert-deftest tos-lint-test-flymake-files ()
  "Errors in included files are shown there; a file is seen as the part that it is."
  (tos-lint-tests--with '(("Part.HC" . "I64 part=size;\n") ("Main.HC" . "#define NAME 1\n#include \"Part\"\nI64 m=part;\n"))
    (with-current-buffer (find-file-noselect "Main.HC")
      (should-not (tos-lint-tests--check))
      (should (equal (tos-lint-tests--elsewhere) `((,(expand-file-name "Part.HC") 1 "TL418"))))
      ;; It isn't saved, and defines what the other one needs.
      (goto-char (point-min))
      (insert "#define size 8\n")
      (should-not (tos-lint-tests--check))
      (should-not (tos-lint-tests--elsewhere))
      (save-buffer))
    (with-current-buffer (find-file-noselect "Part.HC")
      (goto-char (point-max))
      (insert "I64 n=NAME+gone;\n")
      (should (equal (tos-lint-tests--check) '((:error "TL418" "gone")))))
    ;; A file that isn't there yet.
    (with-current-buffer (find-file-noselect "New.HC")
      (insert "#include \"Main\"\nI64 n=part+gone;\n")
      (should (equal (tos-lint-tests--check) '((:error "TL418" "gone")))))
    ;; No file at all.
    (with-current-buffer (generate-new-buffer "a/b")
      (insert "I64 n=gone;\n")
      (should (equal (tos-lint-tests--check) '((:error "TL418" "gone")))))))

(ert-deftest tos-lint-test-flymake-characters ()
  "Columns are bytes there, and characters here."
  (tos-lint-tests--with nil
    (with-current-buffer (find-file-noselect "Utf.HC")
      (set-buffer-file-coding-system 'utf-8-unix)
      (insert "U8 *s=\"äöü€\";I64 a=gone;\n")
      (should (equal (tos-lint-tests--check) '((:error "TL418" "gone"))))
      (set-buffer-file-coding-system 'latin-1-unix)
      (delete-region (point-min) (point-max))
      (insert "U8 *s=\"äöü\";I64 a=gone;\n")
      (should (equal (tos-lint-tests--check) '((:error "TL418" "gone")))))))

(ert-deftest tos-lint-test-flymake-outdated ()
  "A check that is no longer the last one is ended, and tells nothing."
  (tos-lint-tests--with `(("Bad.HC" . ,tos-lint-tests--bad))
    (with-current-buffer (find-file-noselect "Bad.HC")
      (tos-lint-tests--check)
      (insert " ")
      (let (reports first)
        (tos-lint-flymake (lambda (&rest _) (push 'first reports)))
        (setq first tos-lint--process)
        (should (= (length (directory-files temporary-file-directory nil "\\`tos-lint-")) 1))
        (tos-lint-flymake (lambda (&rest _) (push 'second reports)))
        (should-not (process-live-p first))
        (should (= (length (directory-files temporary-file-directory nil "\\`tos-lint-")) 1))
        (tos-lint-tests--wait (lambda () reports))
        (should (equal reports '(second)))
        ;; And one whose buffer is killed.
        (insert " ")
        (tos-lint-flymake (lambda (&rest _) (push 'third reports)))
        (setq first tos-lint--process)
        (set-buffer-modified-p nil)
        (kill-buffer)
        (should-not (process-live-p first))
        (should (equal reports '(second)))
        (should-not (directory-files temporary-file-directory nil "\\`tos-lint-"))))))

(ert-deftest tos-lint-test-flymake-errors ()
  "An error of the program is said once, and there are no diagnostics."
  (tos-lint-tests--with `(("Bad.HC" . ,tos-lint-tests--bad))
    (with-current-buffer (find-file-noselect "Bad.HC")
      (let ((tos-lint--last-error nil) (said nil))
        (setq-local tos-lint-disabled-rules '("TL999"))
        (cl-letf (((symbol-function 'message)
                   (lambda (format &rest args) (push (apply #'format format args) said))))
          (should-not (tos-lint-tests--check))
          (should-not (tos-lint-tests--check)))
        ;; Without a display Flymake's log is told, too.
        (setq said (seq-filter (lambda (text) (string-match-p "\\`tos.*TL999" text)) said))
        (should (equal said '("tos: --disable TL999: there is no such rule; tos lint --list-rules shows them")))
        (setq-local tos-lint-disabled-rules nil)
        (should (= (length (tos-lint-tests--check)) 2))
        ;; The program is gone: nothing stays behind.
        (insert " ")
        (setq-local tos-lint-program "/no/such/tos")
        (should-error (tos-lint-flymake #'ignore))
        (should-not (directory-files temporary-file-directory nil "\\`tos-lint-"))))))

(ert-deftest tos-lint-test-flymake-maybe ()
  "HolyC files are told by their names."
  (tos-lint-tests--with '(("a.txt" . "") ("B.HC" . "") ("C.HH.Z" . "") ("d.hh" . ""))
    (dolist (file '(("a.txt") ("B.HC" . t) ("C.HH.Z" . t) ("d.hh")))
      (with-current-buffer (let ((file-name-handler-alist nil)) (find-file-noselect (car file)))
        (tos-lint-flymake-maybe)
        (should (eq tos-lint-flymake-mode (cdr file)))))))

;;;; Help

(ert-deftest tos-lint-test-help ()
  "The options, what is used, and the tests."
  (tos-lint-tests--with nil
    (tos-lint-help)
    (should (string-prefix-p "usage: tos lint" (with-current-buffer "*tos-lint help*" (buffer-string))))
    (tos-lint-doctor)
    (with-current-buffer "*tos-lint doctor*"
      (should-not (string-search "[!!]" (buffer-string)))
      (should (string-search "[ok] A check: it finds the error in a small file" (buffer-string)))
      (should (string-search "Options       none" (buffer-string))))
    (setq-default tos-lint-disabled-rules '("TL317" "TL999")
                  tos-lint-tree-directory "/nowhere")
    (tos-lint-doctor)
    (with-current-buffer "*tos-lint doctor*"
      (should (string-search "[!!] TempleOS: /nowhere" (buffer-string)))
      (should (string-search "[!!] A check: status 2: tos: --tree /nowhere" (buffer-string)))
      (should (string-search "there is no TL999" (buffer-string))))
    (tos-lint-tests--reset)
    (setq-default tos-lint-program (executable-find "false"))
    (tos-lint-doctor)
    (with-current-buffer "*tos-lint doctor*"
      (should (string-search "[!!] Version: the program doesn't run" (buffer-string))))
    (tos-lint-tests--reset)
    (let (command)
      (cl-letf (((symbol-function 'compilation-start) (lambda (c &rest _) (setq command (list c default-directory)))))
        (tos-lint-run-tests))
      (should (string-suffix-p "python3 -B tests/lint.py" (car command)))
      (should (file-exists-p (expand-file-name "tests/lint.py" (nth 1 command)))))))

(provide 'tos-lint-tests)
;;; tos-lint-tests.el ends here
