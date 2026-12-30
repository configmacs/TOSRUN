;;; tos-lint.el --- Errors and warnings in HolyC files, by TOS  -*- lexical-binding: t; -*-

;; THIS WORK IS IN THE PUBLIC DOMAIN.
;;
;;      THE AUTHOR(S) HEREBY DEDICATE THIS WORK TO THE PUBLIC DOMAIN AND WAIVE
;;      ALL RIGHTS TO THE WORK TO THE EXTENT PERMITTED BY APPLICABLE LAW. THIS
;;      STATEMENT IS AN OVERT AND IRREVOCABLE ACT THAT INDICATES THE INTENTION
;;      TO ABANDON THESE RIGHTS AND ALL ASSOCIATED RIGHTS UNDER COPYRIGHT LAW.
;;
;; THIS WORK IS PROVIDED "AS IS".
;;
;;      THIS WORK IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, INCLUDING
;;      BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
;;      PURPOSE AND MERCHANTABILITY. IN NO EVENT SHALL THE AUTHOR(S) BE LIABLE
;;      FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, INCLUDING ANY CONSEQUENTIAL
;;      OR INCIDENTAL DAMAGES ARISING FROM, OUT OF, OR IN CONNECTION WITH THIS
;;      WORK, OR OTHER DEALINGS WITH THIS WORK TO THE EXTENT PERMITTED BY LAW.
;;
;; IN JURISDICTIONS WHERE THE ABOVE WAIVER IS NOT LEGALLY RECOGNIZED THIS WORK
;; IS LICENSED UNDER THE TERMS OF THE CREATIVE COMMONS ZERO CC0. THE AUTHOR(S)
;; GRANT FULL PERMISSION TO USE, COPY, MODIFY, REDISTRIBUTE OR SELL THIS WORK.
;;
;; Released into the Public Domain as of 2026.

;; Author: Claude (Anthropic) <noreply@anthropic.com>
;;	Jeremy Eaken (BooBite) <boobite@tuta.com>
;; Version: 0.1
;; Package-Requires: ((emacs "31.1"))
;; Keywords: languages, tools

;;; Commentary:

;; "tos lint", a command of TOS, finds errors and warnings in HolyC files
;; with TOS's own compiler.  This package runs it from Emacs.
;;
;;   M-x tos-lint-file                 check a file
;;   M-x tos-lint-directory            all HolyC files in a folder
;;   M-x tos-lint-project              ... in the current project
;;   M-x tos-lint-dired-marked-files   ... that are marked in Dired
;;   M-x tos-lint-tree                 a whole TempleOS
;;   M-x tos-lint-flymake-mode         check a buffer as you type
;;   M-x tos-lint-list-rules           the rules: turn them off and on
;;   M-x tos-lint-explain              what a rule is about
;;   M-x tos-lint-doctor               what is used, and does it work?
;;
;; The first five show what they find in a compilation buffer, with links
;; to the places and to the rules.  A TempleOS has its files compressed;
;; there a link leads to an expanded copy, which is read-only.
;;
;; The package is this one file, and needs no mode for HolyC.  To use it,
;; put it, or the folder it is in, on your `load-path', and write in your
;; init file:
;;
;;   (require 'tos-lint)
;;   (add-hook 'find-file-hook #'tos-lint-flymake-maybe)
;;
;; The second line has each HolyC file checked as you type.
;;
;; The program is the "tos" in the folder above this file, if there is
;; one, or else that in the variable `exec-path'; `tos-lint-program' can
;; name another.  Rules and options can be set for a project, in its
;; .dir-locals.el: the list of rules does it with a key.

;;; Code:

(require 'cl-lib)
(require 'compile)
(require 'flymake)
(require 'help-mode)
(require 'seq)
(require 'subr-x)
(require 'tabulated-list)

(declare-function dired-get-marked-files "dired")
(declare-function project-root "project")

(defgroup tos-lint nil
  "Errors and warnings in HolyC files, found by \"tos lint\"."
  :group 'tools
  :prefix "tos-lint-")

(defcustom tos-lint-program nil
  "The TOS program.
If nil, it is the one that TOS's build.sh makes, in the folder above
that of this file, or else the \"tos\" in the variable `exec-path'."
  :type '(choice (const :tag "Find it" nil) file)
  :risky t)

(defcustom tos-lint-tree-directory nil
  "The TempleOS that files are checked against: its folder, or nil.
With nil, \"tos lint\" finds one: that which a file is in, or else the
one that comes with TOS.  \\[tos-lint-set-tree] sets this."
  :type '(choice (const :tag "The one a file is in, or that of TOS" nil)
                 directory)
  :safe #'string-or-null-p)

(defcustom tos-lint-disabled-rules nil
  "Rules that are off, by their IDs, such as \"TL317\", or names.
\\[tos-lint-list-rules] shows them all and can turn them off."
  :type '(repeat string)
  :safe #'list-of-strings-p)

(defcustom tos-lint-enabled-rules nil
  "Rules that are on although they are off by default, by their IDs or names."
  :type '(repeat string)
  :safe #'list-of-strings-p)

(defcustom tos-lint-aot nil
  "Non-nil means check files as compiled ahead of time, with #ifaot.
They know nothing of the running TempleOS then."
  :type 'boolean
  :safe #'booleanp)

(defcustom tos-lint-werror nil
  "Non-nil means that warnings are errors."
  :type 'boolean
  :safe #'booleanp)

(defcustom tos-lint-quiet nil
  "Non-nil means that notes are not shown."
  :type 'boolean
  :safe #'booleanp)

(defcustom tos-lint-debug-index nil
  "Non-nil means show what is found in TempleOS's own boot files, too.
This is for work on the linter."
  :type 'boolean
  :safe #'booleanp)

(defcustom tos-lint-extra-arguments nil
  "More options for \"tos lint\"."
  :type '(repeat string)
  :risky t)

;; For .dir-locals.el, before this file is loaded.
;;;###autoload (put 'tos-lint-tree-directory 'safe-local-variable #'string-or-null-p)
;;;###autoload (put 'tos-lint-disabled-rules 'safe-local-variable #'list-of-strings-p)
;;;###autoload (put 'tos-lint-enabled-rules 'safe-local-variable #'list-of-strings-p)
;;;###autoload (put 'tos-lint-aot 'safe-local-variable #'booleanp)
;;;###autoload (put 'tos-lint-werror 'safe-local-variable #'booleanp)
;;;###autoload (put 'tos-lint-quiet 'safe-local-variable #'booleanp)
;;;###autoload (put 'tos-lint-debug-index 'safe-local-variable #'booleanp)

;;;; The program

(defconst tos-lint--directory
  (file-name-directory (file-truename (or load-file-name buffer-file-name
                                          default-directory)))
  "The folder that this file is in.")

(defun tos-lint--program (&optional noerror)
  "Return the TOS program.
If there is none, signal an error, or with NOERROR return nil."
  (let ((built (expand-file-name "../tos" tos-lint--directory)))
    (cond (tos-lint-program
           (or (executable-find tos-lint-program)
               (unless noerror
                 (user-error "`tos-lint-program' names no program: %s"
                             tos-lint-program))))
          ((and (file-regular-p built) (file-executable-p built)) built)
          ((executable-find "tos"))
          ((not noerror)
           (user-error "Set `tos-lint-program' to the TOS program first")))))

(defun tos-lint--output (&rest arguments)
  "Return what the program prints with ARGUMENTS, or nil if it can't."
  (when-let* ((program (tos-lint--program t)))
    (with-temp-buffer
      (and (eq 0 (ignore-errors
                   (apply #'call-process program nil '(t nil) nil arguments)))
           (buffer-string)))))

(defun tos-lint--near (name)
  "Return the file or folder NAME that is beside the program, or nil.
It is looked for in the folder above this file, too."
  (seq-find #'file-exists-p
            (delq nil
                  (list (expand-file-name (concat "../" name) tos-lint--directory)
                        (when-let* ((program (tos-lint--program t)))
                          (expand-file-name
                           name (file-name-directory (file-truename program))))))))

(defconst tos-lint--file-regexp "\\.\\(?:HC\\|HH\\|PRJ\\)\\(?:\\.Z\\)?\\'"
  "What the names of HolyC files end with.")

(defun tos-lint--holyc-p (file)
  "Return non-nil if FILE has the name of a HolyC file, in any letters."
  (let ((case-fold-search t))
    (and file (string-match-p tos-lint--file-regexp file))))

(defun tos-lint--tree-p (directory)
  "Return non-nil if DIRECTORY is a TempleOS."
  (or (file-exists-p (expand-file-name "Kernel/KernelA.HH.Z" directory))
      (file-exists-p (expand-file-name "Kernel/KernelA.HH" directory))))

;;;; Options

(defun tos-lint--options ()
  "Return the options that the variables of the current buffer stand for."
  (append (when tos-lint-tree-directory
            (list "--tree" (expand-file-name tos-lint-tree-directory)))
          (when tos-lint-aot (list "--aot"))
          (when tos-lint-werror (list "--werror"))
          (when tos-lint-quiet (list "--quiet"))
          (when tos-lint-debug-index (list "--debug-index"))
          (mapcan (lambda (rule) (list "--disable" rule))
                  (seq-uniq tos-lint-disabled-rules))
          (mapcan (lambda (rule) (list "--enable" rule))
                  (seq-uniq tos-lint-enabled-rules))
          tos-lint-extra-arguments))

(defun tos-lint--apply-directory-variables ()
  "Give the current buffer the variables that its folder's .dir-locals.el sets."
  (let ((enable-local-variables :safe)
        (enable-local-eval nil)
        (inhibit-message t))
    (hack-dir-local-variables-non-file-buffer)))

(defun tos-lint--options-for (directory &optional file)
  "Return the options for the files in DIRECTORY, or for FILE.
A buffer that visits FILE can have some of its own."
  (if-let* ((buffer (and file (find-buffer-visiting file))))
      (with-current-buffer buffer (tos-lint--options))
    (with-temp-buffer
      (setq default-directory directory)
      (tos-lint--apply-directory-variables)
      (tos-lint--options))))

(defun tos-lint--change-everywhere (function &rest variables)
  "Call FUNCTION for the default values of VARIABLES, and for local ones.
It sets them.  Then check the buffers again that Flymake checks."
  (with-temp-buffer
    (funcall function)
    (dolist (variable variables)
      (when (local-variable-p variable)
        (set-default variable (symbol-value variable)))))
  (dolist (buffer (buffer-list))
    (with-current-buffer buffer
      (when (seq-some #'local-variable-p variables)
        (funcall function))))
  (tos-lint--refresh))

(defun tos-lint--refresh ()
  "Have Flymake check again what it checks with \"tos lint\"."
  (dolist (buffer (buffer-list))
    (with-current-buffer buffer
      (when (and (bound-and-true-p tos-lint-flymake-mode) flymake-mode)
        (flymake-start t)))))

(defun tos-lint--project-directory ()
  "Return the folder of the current project, or else the current folder."
  (file-name-as-directory
   (expand-file-name
    (if-let* ((project (and (fboundp 'project-current) (project-current))))
        (project-root project)
      default-directory))))

(defun tos-lint--save-for-directory (&rest variables)
  "Save the values of VARIABLES in the .dir-locals.el of the project.
The buffers that visit files there get them, too."
  (let* ((directory (tos-lint--project-directory))
         (file (expand-file-name dir-locals-file directory))
         (open (find-buffer-visiting file)))
    (save-window-excursion
      (dolist (variable variables)
        (add-dir-local-variable nil variable (symbol-value variable) file))
      (with-current-buffer (find-buffer-visiting file)
        (save-buffer)
        (unless open (kill-buffer))))
    (dolist (buffer (buffer-list))
      (with-current-buffer buffer
        (when (and (not (string-prefix-p " " (buffer-name)))
                   (not (file-remote-p default-directory))
                   (file-in-directory-p default-directory directory))
          (tos-lint--apply-directory-variables))))
    (tos-lint--refresh)
    (message "Saved in %s" (abbreviate-file-name file))))

(defun tos-lint--read-where (prompt)
  "Read with PROMPT what a choice is for: `session', `directory' or `user'."
  (intern (completing-read prompt '("session" "directory" "user") nil t)))

(defmacro tos-lint--define-toggle (name variable doc)
  "Define the command NAME that turns VARIABLE on or off, with the text DOC."
  `(defun ,name (&optional arg)
     ,(concat doc "\nWith a prefix argument, turn it on if ARG is positive, else off.
This is for the current session.")
     (interactive "P")
     (let ((on (if arg (> (prefix-numeric-value arg) 0) (not ,variable))))
       (tos-lint--change-everywhere (lambda () (setq-local ,variable on)) ',variable)
       (message "%s is %s" ',variable (if on "on" "off")))))

;;;###autoload (autoload 'tos-lint-toggle-aot "tos-lint" nil t)
(tos-lint--define-toggle tos-lint-toggle-aot tos-lint-aot
  "Check files as compiled ahead of time, with #ifaot, or no longer.")

;;;###autoload (autoload 'tos-lint-toggle-werror "tos-lint" nil t)
(tos-lint--define-toggle tos-lint-toggle-werror tos-lint-werror
  "Treat warnings as errors, or no longer.")

;;;###autoload (autoload 'tos-lint-toggle-quiet "tos-lint" nil t)
(tos-lint--define-toggle tos-lint-toggle-quiet tos-lint-quiet
  "Hide notes, or show them again.")

;;;###autoload
(defun tos-lint-set-tree (directory &optional where)
  "Check files against the TempleOS in DIRECTORY.
With nil, or nothing at the prompt, \"tos lint\" finds one itself: that
which a file is in, or else the one that comes with TOS.
WHERE is what this is for: `session', the default; `directory', to save
it in the .dir-locals.el of the project; or `user', to save it with your
other options.  Interactively, a prefix argument asks for WHERE."
  (interactive
   (list (read-directory-name "TempleOS, the folder with Kernel/ (nothing: find it): "
                              tos-lint-tree-directory "" t)
         (and current-prefix-arg (tos-lint--read-where "Use it for: "))))
  (setq directory (and directory (not (string-empty-p directory))
                       (directory-file-name (expand-file-name directory))))
  (when (and directory (not (tos-lint--tree-p directory)))
    (user-error "%s is no TempleOS: there is no Kernel/KernelA.HH in it" directory))
  (pcase where
    ('directory
     (setq-local tos-lint-tree-directory directory)
     (tos-lint--save-for-directory 'tos-lint-tree-directory))
    (_
     (tos-lint--change-everywhere
      (lambda () (setq-local tos-lint-tree-directory directory))
      'tos-lint-tree-directory)
     (when (eq where 'user)
       (customize-save-variable 'tos-lint-tree-directory directory))
     (message "Files are checked against %s"
              (or directory "the TempleOS they are in, or that of TOS")))))

;;;; Findings

(defconst tos-lint--finding-regexp
  (concat "^\\(.+?\\):\\([0-9]+\\):\\([0-9]+\\): "
          "\\(?:error\\|\\(warning\\)\\|\\(note\\)\\): "
          "\\(.*\\) \\[\\(\\(TL[0-9]+\\) [-a-z0-9]+\\)\\]$")
  "A finding of \"tos lint\".
The groups are the file, line, column, warning, note, text, rule and its ID.")

(defconst tos-lint--summary-regexp
  "^tos: \\([0-9]+\\) errors?, \\([0-9]+\\) warnings?, \\([0-9]+\\) notes? in \\([0-9]+\\) files?$"
  "The last line of \"tos lint\".")

(defun tos-lint--findings (output)
  "Return the findings in OUTPUT, a list of (FILE LINE COLUMN TYPE TEXT ID).
TYPE is `:error', `:warning' or `:note'."
  (let ((start 0) findings)
    (while (string-match tos-lint--finding-regexp output start)
      (setq start (match-end 0))
      (push (list (match-string 1 output)
                  (string-to-number (match-string 2 output))
                  (string-to-number (match-string 3 output))
                  (cond ((match-beginning 4) :warning) ((match-beginning 5) :note)
                        (t :error))
                  (match-string 6 output)
                  (match-string 8 output))
            findings))
    (nreverse findings)))

(defvar tos-lint--last-summary nil
  "The last line of the last check, without \"tos: \", and when it was.")

(defun tos-lint--note-summary (output)
  "Keep the last line of OUTPUT, and return it."
  (when (string-match tos-lint--summary-regexp output)
    (car (setq tos-lint--last-summary
               (cons (substring (match-string 0 output) 5) (current-time))))))

;;;###autoload
(defun tos-lint-show-summary ()
  "Show how much the last check found."
  (interactive)
  (message "%s" (tos-lint--summary)))

(defun tos-lint--summary ()
  "Return a sentence about the last check."
  (if tos-lint--last-summary
      (format "%s, at %s" (car tos-lint--last-summary)
              (format-time-string "%H:%M" (cdr tos-lint--last-summary)))
    "Nothing has been checked yet"))

;;;; Files that Emacs can't show as they are

(defvar tos-lint--leftovers nil
  "Files and folders to delete when Emacs ends.")

(defun tos-lint--clean-up ()
  "Delete the temporary files that are left."
  (dolist (file tos-lint--leftovers)
    (ignore-errors
      (if (file-directory-p file) (delete-directory file t) (delete-file file))))
  (setq tos-lint--leftovers nil))

(add-hook 'kill-emacs-hook #'tos-lint--clean-up)

(defun tos-lint--temporary-folder ()
  "Make a folder that is there until Emacs ends, and return it."
  (let ((folder (make-temp-file "tos-lint-" t)))
    (push folder tos-lint--leftovers)
    folder))

(defvar tos-lint--copies nil
  "The folder of the copies, or nil if there are none yet.")

(defvar-local tos-lint--original nil
  "The file that the current buffer shows a copy of, or nil.")
(put 'tos-lint--original 'permanent-local t)

(defun tos-lint--file ()
  "Return the file that the current buffer visits, also if it shows a copy."
  (or tos-lint--original buffer-file-name))

(defun tos-lint--part-of-tos-p (file)
  "Return non-nil if FILE is in the TempleOS that comes with TOS."
  (when-let* ((program (tos-lint--program t))
              (folder (file-name-directory (file-truename program))))
    (seq-some (lambda (disk) (string-prefix-p (expand-file-name disk folder) file))
              '("disk/" "../share/tos/disk/"))))

(defun tos-lint--shown-file (file)
  "Return the file to show for FILE, which has a finding.
That is FILE itself, or a read-only copy of its text: of a compressed
file (.Z), and of one in the TempleOS that comes with TOS, which is not
to be changed.  But a buffer that visits FILE already is good enough."
  (setq file (expand-file-name file))
  (if (or (not (or (string-suffix-p ".Z" file t) (tos-lint--part-of-tos-p file)))
          (find-buffer-visiting file)
          (not (file-readable-p file)))
      file
    (unless (and tos-lint--copies (file-directory-p tos-lint--copies))
      (setq tos-lint--copies (tos-lint--temporary-folder))
      (add-hook 'find-file-hook #'tos-lint--copy-opened))
    (let ((copy (concat tos-lint--copies
                        (replace-regexp-in-string "\\.[Zz]\\'" "" file))))
      (when (or (not (file-exists-p copy)) (file-newer-than-file-p file copy))
        (tos-lint--copy file copy))
      copy)))

(defun tos-lint--copy (file copy)
  "Write the text of FILE to COPY.
It ends where the pictures begin, and has only characters that Emacs
knows, each in its column."
  (make-directory (file-name-directory copy) t)
  (when (file-exists-p copy) (delete-file copy))
  (with-temp-buffer
    (set-buffer-multibyte nil)
    (let ((coding-system-for-read 'no-conversion))
      (unless (eq 0 (call-process (tos-lint--program) nil '(t nil) nil
                                  "extract" "expand" "--" file))
        (error "Can't expand %s" file)))
    (goto-char (point-min))
    (when (search-forward "\0" nil t)
      (delete-region (1- (point)) (point-max)))
    (subst-char-in-region (point-min) (point-max) #x1f ?\s)       ; another blank
    (let ((text (decode-coding-string (buffer-string) 'cp437-unix))
          (coding-system-for-write 'utf-8-unix))
      (write-region text nil copy nil 'silent)))
  (set-file-modes copy #o400))

(defun tos-lint--copy-opened ()
  "Say in a buffer that visits a copy what it is."
  (when (and tos-lint--copies buffer-file-name
             (string-prefix-p (concat tos-lint--copies "/") buffer-file-name))
    (let ((file (substring buffer-file-name (length tos-lint--copies))))
      (setq tos-lint--original (if (file-exists-p file) file (concat file ".Z"))
            default-directory (file-name-directory file)
            buffer-read-only t
            header-line-format
            (format " A copy of %s" (abbreviate-file-name tos-lint--original))))))

;;;; Rules

(defvar tos-lint--rules nil
  "The rules of a program: (PROGRAM TIME . RULES).")

(defun tos-lint--rules ()
  "Return the rules, a list of (ID SEVERITY NAME TEXT OFF).
SEVERITY is a symbol, and OFF is non-nil for a rule that is off by default."
  (let* ((program (tos-lint--program))
         (time (file-attribute-modification-time
                (file-attributes (file-truename program)))))
    (unless (and (equal program (car tos-lint--rules))
                 (equal time (cadr tos-lint--rules)))
      (let ((output (or (tos-lint--output "lint" "--list-rules")
                        (user-error "This program has no rules: %s" program)))
            (start 0) rules)
        (while (string-match
                (concat "^\\(TL[0-9]+\\) +\\(error\\|warning\\|note\\) +\\([-a-z0-9]+\\) +"
                        "\\(.*?\\)\\( +(off by default: --enable)\\)?$")
                output start)
          (setq start (match-end 0))
          (push (list (match-string 1 output) (intern (match-string 2 output))
                      (match-string 3 output) (match-string 4 output)
                      (and (match-beginning 5) t))
                rules))
        (setq tos-lint--rules (cons program (cons time (nreverse rules))))))
    (cddr tos-lint--rules)))

(defun tos-lint--rule (id)
  "Return the rule with this ID or name, or signal an error."
  (or (seq-find (lambda (rule) (or (equal id (car rule)) (equal id (nth 2 rule))))
                (tos-lint--rules))
      (user-error "There is no rule %s" id)))

(defun tos-lint--listed-p (rule list)
  "Return non-nil if RULE is in LIST, by its ID or its name."
  (or (member (nth 0 rule) list) (member (nth 2 rule) list)))

(defun tos-lint--on-p (rule)
  "Return non-nil if RULE is on in the current buffer."
  (cond ((tos-lint--listed-p rule tos-lint-enabled-rules) t)
        ((tos-lint--listed-p rule tos-lint-disabled-rules) nil)
        (t (not (nth 4 rule)))))

(defun tos-lint--set-here (rule on)
  "Turn RULE ON or off in the current buffer only."
  (let ((others (lambda (list)
                  (seq-remove (lambda (id) (tos-lint--listed-p rule (list id))) list)))
        (id (list (car rule))))
    (setq-local tos-lint-disabled-rules
                (append (funcall others tos-lint-disabled-rules)
                        (and (not on) (not (nth 4 rule)) id))
                tos-lint-enabled-rules
                (append (funcall others tos-lint-enabled-rules)
                        (and on (nth 4 rule) id)))))

(defun tos-lint--set-rule (id on where)
  "Turn the rule ID ON or off for WHERE, as `tos-lint-disable-rule' does."
  (let ((rule (tos-lint--rule id))
        (variables '(tos-lint-disabled-rules tos-lint-enabled-rules)))
    (pcase where
      ('directory
       (tos-lint--set-here rule on)
       (apply #'tos-lint--save-for-directory variables))
      (_
       (apply #'tos-lint--change-everywhere
              (lambda () (tos-lint--set-here rule on)) variables)
       (when (eq where 'user) (tos-lint--save-rules))))
    (message "%s %s is %s" (nth 0 rule) (nth 2 rule) (if on "on" "off"))))

(defun tos-lint--save-rules ()
  "Save the rules that are off or on with the user's other options."
  (dolist (variable '(tos-lint-disabled-rules tos-lint-enabled-rules))
    (customize-save-variable variable (default-value variable))))

(defconst tos-lint--origin "tos lint" "The origin of the diagnostics in Flymake.")

(defun tos-lint--rule-at-point ()
  "Return the ID of the rule at point, or of a finding there, or nil."
  (or (and (derived-mode-p 'tabulated-list-mode) (tabulated-list-get-id))
      (let ((word (thing-at-point 'symbol t)))
        (and word (string-match-p "\\`TL[0-9]+\\'" word) word))
      (save-excursion
        (forward-line 0)
        (and (re-search-forward "\\[\\(TL[0-9]+\\) [-a-z0-9]+\\]$" (line-end-position) t)
             (match-string-no-properties 1)))
      (seq-some (lambda (diagnostic)
                  (and (equal (flymake-diagnostic-origin diagnostic) tos-lint--origin)
                       (flymake-diagnostic-code diagnostic)))
                (and flymake-mode
                     (or (flymake-diagnostics (point))
                         (flymake-diagnostics (pos-bol) (pos-eol)))))))

(defun tos-lint--read-rule (prompt)
  "Read the ID or the name of a rule with PROMPT; the default is that at point."
  (let* ((rules (tos-lint--rules))
         (default (tos-lint--rule-at-point))
         (completion-extra-properties
          (list :annotation-function
                (lambda (candidate)
                  (pcase-let ((`(,id ,severity ,name ,text . ,_) (tos-lint--rule candidate)))
                    (format "  %-8s %-25s %s" severity
                            (if (equal id candidate) name id)
                            (truncate-string-to-width text 70 nil nil t))))))
         (completion-ignore-case t))
    (completing-read (format-prompt prompt default)
                     (append (mapcar #'car rules) (mapcar (lambda (rule) (nth 2 rule)) rules))
                     nil t nil nil default)))

(defun tos-lint--rule-arguments (prompt)
  "Read the arguments of a command that turns a rule off or on, with PROMPT."
  (list (tos-lint--read-rule prompt)
        (and current-prefix-arg (tos-lint--read-where "For: "))))

;;;###autoload
(defun tos-lint-disable-rule (id &optional where)
  "Turn off the rule with this ID, such as \"TL317\".
WHERE is what this is for: `session', the default; `directory', to save
it in the .dir-locals.el of the project; or `user', to save it with your
other options.  Interactively, a prefix argument asks for WHERE."
  (interactive (tos-lint--rule-arguments "Turn off the rule"))
  (tos-lint--set-rule id nil where))

;;;###autoload
(defun tos-lint-enable-rule (id &optional where)
  "Turn on the rule with this ID, also one that is off by default.
WHERE is as in `tos-lint-disable-rule'."
  (interactive (tos-lint--rule-arguments "Turn on the rule"))
  (tos-lint--set-rule id t where))

(defun tos-lint--in-holyc-mode (code)
  "Return CODE with the faces of the mode that you have for HolyC, if any."
  (let ((mode (let ((case-fold-search nil))
                (assoc-default "X.HC" auto-mode-alist #'string-match))))
    (or (and (functionp mode)
             (ignore-errors
               (with-temp-buffer
                 (insert code)
                 (delay-mode-hooks (funcall mode))
                 (font-lock-ensure)
                 ;; `face' would be taken off by the help buffer's Font Lock.
                 (let ((at (point-min)) next)
                   (while (< at (point-max))
                     (setq next (next-single-property-change at 'face nil (point-max)))
                     (put-text-property at next 'font-lock-face (get-text-property at 'face))
                     (setq at next)))
                 (buffer-string))))
        code)))

(defun tos-lint--example (id)
  "Return the test case of the rule ID, or nil if it isn't there."
  (when-let* ((file (tos-lint--near (format "tests/lint/%s.HC" id))))
    (with-temp-buffer
      (insert-file-contents file)
      (goto-char (point-min))
      (delete-region (point) (if (looking-at "// tos lint: .*\n") (match-end 0) (point)))
      (tos-lint--in-holyc-mode (buffer-string)))))

;;;###autoload
(defun tos-lint-explain (id)
  "Describe the rule with this ID, such as \"TL317\", with an example.
Interactively, the default is the rule of the finding at point."
  (interactive (list (tos-lint--read-rule "Explain the rule")))
  (let* ((rule (tos-lint--rule id))
         (id (car rule))
         (on (tos-lint--on-p rule))
         (text (or (tos-lint--output "lint" "--explain" id) (nth 3 rule)))
         (example (tos-lint--example id)))
    (help-setup-xref (list #'tos-lint-explain id)
                     (called-interactively-p 'interactive))
    (with-help-window (help-buffer)
      (with-current-buffer standard-output
        (insert (string-trim text) "\n\n"
                (if on "It is on." "It is off.") "  ")
        (insert-text-button (if on "Turn it off" "Turn it on")
                            'follow-link t
                            'action (lambda (_)
                                      (tos-lint--set-rule id (not on) nil)
                                      (tos-lint-explain id)))
        (insert "   ")
        (insert-text-button "List all rules" 'follow-link t
                            'action (lambda (_) (tos-lint-list-rules)))
        (insert "\n")
        (when example
          (insert "\nAn example.  It is found where a line, or with +1 the one before it,\n"
                  "has \"expect: " id "\".\n\n"
                  example))))))

;;;; The list of rules

(defvar-keymap tos-lint-rules-mode-map
  :doc "Keymap of `tos-lint-rules-mode'."
  "RET" #'tos-lint-explain-here
  "e"   #'tos-lint-explain-here
  "t"   #'tos-lint-rules-toggle
  "d"   #'tos-lint-rules-toggle
  "f"   #'tos-lint-rules-filter
  "S"   #'tos-lint-rules-save
  "D"   #'tos-lint-rules-save-for-directory)

(defvar-local tos-lint--severity nil
  "The severity of the rules that the list shows, or nil for all.")

(define-derived-mode tos-lint-rules-mode tabulated-list-mode "TOS Lint Rules"
  "The rules of \"tos lint\", and whether they are on.
\\<tos-lint-rules-mode-map>
\\[tos-lint-explain-here] explains the rule on the line, and \\[tos-lint-rules-toggle] turns it off, or on again,
for this session.  \\[tos-lint-rules-save] saves what is off and on with your other options,
and \\[tos-lint-rules-save-for-directory] for the project, in its .dir-locals.el.
\\[tos-lint-rules-filter] shows the rules of one severity.

\\{tos-lint-rules-mode-map}"
  :interactive nil
  (setq tabulated-list-format
        [("Rule" 6 t) ("Severity" 8 t) ("State" 5 t) ("Name" 25 t) ("What it is about" 0 nil)]
        tabulated-list-sort-key '("Rule")
        tabulated-list-entries #'tos-lint--rule-entries)
  (tabulated-list-init-header))

(defun tos-lint--rule-entries ()
  "Return the lines of the list of rules."
  (mapcar
   (lambda (rule)
     (pcase-let ((`(,id ,severity ,name ,text ,off) rule))
       (list id
             (vector (propertize id 'face 'font-lock-constant-face)
                     (propertize (symbol-name severity)
                                 'face (pcase severity
                                         ('error 'compilation-error)
                                         ('warning 'compilation-warning)
                                         (_ 'compilation-info)))
                     (if (tos-lint--on-p rule) (propertize "on" 'face 'success)
                       (propertize "off" 'face 'shadow))
                     name
                     (if off (concat text "  (off by default)") text)))))
   (seq-filter (lambda (rule) (memq tos-lint--severity (list nil (nth 1 rule))))
               (tos-lint--rules))))

;;;###autoload
(defun tos-lint-list-rules ()
  "List the rules of \"tos lint\", and turn them off and on.
It shows what holds for the project of the current buffer."
  (interactive)
  (let ((directory default-directory)
        (buffer (get-buffer-create "*tos-lint rules*")))
    (tos-lint--rules)                   ; an error now, if there is no program
    (with-current-buffer buffer
      (tos-lint-rules-mode)
      (setq default-directory directory)
      (tos-lint--apply-directory-variables)
      (tabulated-list-print))
    (pop-to-buffer buffer)))

(defun tos-lint-explain-here ()
  "Explain the rule on this line."
  (interactive)
  (tos-lint-explain (or (tos-lint--rule-at-point) (user-error "No rule here"))))

(defun tos-lint-rules-toggle ()
  "Turn the rule on this line off, or on again, for this session."
  (interactive nil tos-lint-rules-mode)
  (let ((rule (tos-lint--rule (or (tabulated-list-get-id) (user-error "No rule here")))))
    (tos-lint--set-rule (car rule) (not (tos-lint--on-p rule)) nil)
    (tabulated-list-print t)))

(defun tos-lint-rules-filter (severity)
  "Show only the rules of SEVERITY: `error', `warning' or `note'; nil is all."
  (interactive
   (let ((answer (completing-read "Show: " '("all" "error" "warning" "note") nil t)))
     (list (and (not (equal answer "all")) (intern answer))))
   tos-lint-rules-mode)
  (setq tos-lint--severity severity)
  (tabulated-list-print t))

(defun tos-lint-rules-save ()
  "Save which rules are off and on with your other options."
  (interactive nil tos-lint-rules-mode)
  (tos-lint--save-rules)
  (message "Saved with your other options"))

(defun tos-lint-rules-save-for-directory ()
  "Save which rules are off and on in the .dir-locals.el of the project."
  (interactive nil tos-lint-rules-mode)
  (tos-lint--save-for-directory 'tos-lint-disabled-rules 'tos-lint-enabled-rules))

;;;; In a compilation buffer

(defvar-keymap tos-lint-compilation-mode-map
  :doc "Keymap of `tos-lint-compilation-mode'."
  "e" #'tos-lint-explain-here
  "d" #'tos-lint-disable-rule
  "E" #'tos-lint-enable-rule
  "r" #'tos-lint-list-rules
  "s" #'tos-lint-show-summary
  "g" #'tos-lint-again)

(defvar-local tos-lint--arguments nil
  "What was checked in this buffer: the arguments of `tos-lint--compile'.")

(define-derived-mode tos-lint-compilation-mode compilation-mode "TOS Lint"
  "What \"tos lint\" finds.
\\<tos-lint-compilation-mode-map>
Each finding is a link to its place, and each rule one to what it is about,
as is \\[tos-lint-explain-here].  \\[tos-lint-disable-rule] turns a rule off, \\[tos-lint-enable-rule] on.  \\[tos-lint-again] checks again.

\\{tos-lint-compilation-mode-map}"
  (setq-local compilation-error-regexp-alist '(tos-lint)
              compilation-error-regexp-alist-alist
              `((tos-lint ,tos-lint--finding-regexp 1 2 3 (4 . 5)))
              ;; The columns are bytes, from 1.
              compilation-error-screen-columns nil
              compilation-first-column 1
              compilation-parse-errors-filename-function #'tos-lint--shown-file
              compilation-exit-message-function #'tos-lint--exit-message)
  (font-lock-add-keywords nil '(("^tos: .*" . 'bold)))
  (add-hook 'compilation-filter-hook #'tos-lint--make-buttons nil t)
  (add-hook 'compilation-finish-functions #'tos-lint--finished nil t))

(defun tos-lint--exit-message (status code message)
  "Say how a check ended: STATUS, CODE and MESSAGE are those of the process."
  (pcase (and (eq status 'exit) code)
    (0 '("finished\n" . "no errors"))
    (1 '("finished, there are errors\n" . "errors"))
    (_ (cons message (format "%s [%s]" status code)))))

(defun tos-lint--make-buttons ()
  "Make buttons of the rules in new output."
  (save-excursion
    (goto-char compilation-filter-start)
    (forward-line 0)
    ;; The mode has read these lines, and would count them once more.
    (with-silent-modifications
      (while (re-search-forward tos-lint--finding-regexp nil t)
        (let ((id (match-string-no-properties 8)))
          (make-text-button (match-beginning 7) (match-end 7)
                            'help-echo "What is this rule about?"
                            'follow-link t
                            'action (lambda (_) (tos-lint-explain id))))))))

(defun tos-lint--finished (buffer _status)
  "Show the last line of the check in BUFFER."
  (when-let* ((summary (tos-lint--note-summary
                        (with-current-buffer buffer
                          (buffer-substring-no-properties (point-min) (point-max))))))
    (message "%s" summary)))

(defun tos-lint--compile (directory paths &optional options)
  "Check PATHS in the folder DIRECTORY, and show what is found.
OPTIONS come after those that the variables stand for.  Return the buffer."
  (when (file-remote-p (expand-file-name directory))
    (user-error "\"tos lint\" can't check files of other computers"))
  (let* ((paths (mapcar #'expand-file-name paths))
         (default-directory (file-name-as-directory (expand-file-name directory)))
         (paths (mapcar (lambda (path)
                          (let ((name (directory-file-name (file-relative-name path))))
                            (if (string-prefix-p "-" name) (concat "./" name) name)))
                        paths))
         (command (append (list (tos-lint--program) "lint")
                          (tos-lint--options-for
                           default-directory (and paths (null (cdr paths)) (car paths)))
                          options paths))
         (compilation-always-kill t)
         (buffer (compilation-start (mapconcat #'shell-quote-argument command " ")
                                    #'tos-lint-compilation-mode
                                    (lambda (_) "*tos-lint*"))))
    (with-current-buffer buffer
      (setq tos-lint--arguments (list default-directory paths options)))
    buffer))

(defun tos-lint-again ()
  "Check the same files once more, with the options as they are now."
  (interactive nil tos-lint-compilation-mode)
  (tos-lint--save-buffers)
  (apply #'tos-lint--compile (or tos-lint--arguments (user-error "Nothing was checked here"))))

(defun tos-lint--save-buffers ()
  "Offer to save the HolyC files that have changes, as `compile' does."
  (save-some-buffers (not compilation-ask-about-save)
                     (lambda () (tos-lint--holyc-p buffer-file-name))))

;;;###autoload
(defun tos-lint-file (file)
  "Check FILE with \"tos lint\", and show what is found.
Interactively, it is that of the current buffer if this is HolyC."
  (interactive
   (list (if (tos-lint--holyc-p (tos-lint--file)) (tos-lint--file)
           (read-file-name "Check HolyC file: " nil nil t))))
  (setq file (expand-file-name file))
  (when-let* ((buffer (find-buffer-visiting file)))
    (with-current-buffer buffer
      (when (and (buffer-modified-p)
                 (or (not compilation-ask-about-save)
                     (y-or-n-p (format "Save %s first? " (buffer-name)))))
        (save-buffer))))
  (tos-lint--compile (file-name-directory file) (list file)))

;;;###autoload
(defun tos-lint-directory (directory)
  "Check all HolyC files in DIRECTORY and the folders below it."
  (interactive (list (read-directory-name "Check HolyC files in: " nil nil t)))
  (tos-lint--save-buffers)
  (tos-lint--compile directory (list directory)))

;;;###autoload
(defun tos-lint-project ()
  "Check all HolyC files of the current project."
  (interactive)
  (tos-lint-directory (tos-lint--project-directory)))

;;;###autoload
(defun tos-lint-tree (&optional directory)
  "Check a whole TempleOS: \"tos lint --all\".
It is the one in DIRECTORY; with nil, that in `tos-lint-tree-directory',
the one that the current folder is in, or the one that comes with TOS.
Interactively, a prefix argument asks for DIRECTORY."
  (interactive
   (list (and current-prefix-arg
              (read-directory-name "Check the TempleOS in: " nil nil t))))
  (when (and directory (not (tos-lint--tree-p directory)))
    (user-error "%s is no TempleOS: there is no Kernel/KernelA.HH in it" directory))
  (tos-lint--save-buffers)
  (tos-lint--compile (or directory default-directory) nil
                     (append (and directory (list "--tree" (expand-file-name directory)))
                             '("--all"))))

;;;###autoload
(defun tos-lint-dired-marked-files ()
  "Check the HolyC files and the folders that are marked in Dired."
  (interactive)
  (unless (derived-mode-p 'dired-mode) (user-error "This isn't Dired"))
  (let ((files (seq-filter (lambda (file)
                             (or (tos-lint--holyc-p file) (file-directory-p file)))
                           (dired-get-marked-files))))
    (unless files (user-error "No HolyC file is marked"))
    (tos-lint--save-buffers)
    (tos-lint--compile default-directory files)))

;;;; Flymake

(defvar-local tos-lint--process nil
  "The process that checks the current buffer for Flymake.")

(defvar tos-lint--last-error nil
  "The last error of the program that was shown.")

(defun tos-lint--write-copy (file)
  "Write the text of the current buffer to a file that stands for FILE.
That is .tos-lint~NAME in a folder of its own, and NAME there is a link
to FILE.  \"tos lint\" takes the one for the other, so #includes work in
both directions, and nothing is written beside your files.  If FILE is
nil, the buffer is no file yet."
  (let* ((name (if file (file-name-nondirectory file)
                 (string-replace "/" "!" (buffer-name))))
         ;; What is compressed in the file isn't in the buffer.
         (name (replace-regexp-in-string "\\.[Zz]\\'" "" name))
         (folder (tos-lint--temporary-folder))
         (copy (expand-file-name (concat ".tos-lint~" name) folder))
         (coding-system-for-write (or buffer-file-coding-system 'utf-8-unix))
         (write-region-inhibit-fsync t))
    (when file (make-symbolic-link file (expand-file-name name folder)))
    (save-restriction
      (widen)
      (write-region nil nil copy nil 'silent))
    copy))

(defun tos-lint--remove-copy (copy)
  "Delete the folder of COPY, which `tos-lint--write-copy' made."
  (let ((folder (directory-file-name (file-name-directory copy))))
    (ignore-errors (delete-directory folder t))
    (setq tos-lint--leftovers (delete folder tos-lint--leftovers))))

(defun tos-lint--stop ()
  "End the check of the current buffer, if there is one."
  (when tos-lint--process
    ;; First, so that the sentinel drops what it has found.
    (delete-process (prog1 tos-lint--process (setq tos-lint--process nil)))))

(defun tos-lint--character-column (line column)
  "Return the column of byte COLUMN in LINE as a number of characters.
Both columns count from 1."
  (save-excursion
    (goto-char (point-min))
    (forward-line (1- line))
    (let ((text (buffer-substring-no-properties (point) (pos-eol)))
          (coding (or buffer-file-coding-system 'utf-8-unix)))
      (if (or tos-lint--original        ; a copy has a character for each byte
              (string-match-p "\\`[[:ascii:]]*\\'" text))
          column
        (let ((bytes (encode-coding-string text coding t)))
          (1+ (length (decode-coding-string
                       (substring bytes 0 (min (1- column) (length bytes)))
                       coding t))))))))

(defun tos-lint--diagnostic (finding checked buffer)
  "Return what Flymake is to show for FINDING.
CHECKED is the file that was checked for BUFFER."
  (pcase-let* ((`(,file ,line ,column ,type ,text ,id) finding)
               (info (list tos-lint--origin id text)))
    (if (not (equal file checked))
        (flymake-make-diagnostic (tos-lint--shown-file file) (cons line column)
                                 nil type info)
      (save-restriction
        (widen)
        (when-let* ((region (flymake-diag-region
                             buffer line (tos-lint--character-column line column))))
          (flymake-make-diagnostic buffer (car region) (cdr region) type info))))))

;;;###autoload
(defun tos-lint-flymake (report &rest _)
  "Check the current buffer with \"tos lint\" and call REPORT, for Flymake.
`tos-lint-flymake-mode' puts this in `flymake-diagnostic-functions'."
  (tos-lint--stop)
  (when (file-remote-p (or buffer-file-name default-directory))
    (error "\"tos lint\" can't check files of other computers"))
  (let* ((buffer (current-buffer))
         (file (and (tos-lint--file) (expand-file-name (tos-lint--file))))
         (folder (if (and file (file-directory-p (file-name-directory file)))
                     (file-name-directory file)
                   default-directory))
         (command (append (list (tos-lint--program) "lint") (tos-lint--options)))
         (copy (and (or (buffer-modified-p) (not file) (not (file-exists-p file)))
                    (tos-lint--write-copy file)))
         (checked (or copy file))
         (output (generate-new-buffer " *tos-lint*" t))
         (clean-up (lambda ()
                     (when copy (tos-lint--remove-copy copy))
                     (kill-buffer output))))
    (condition-case err
        (let ((default-directory folder))
          (setq tos-lint--process
                (make-process
                 :name "tos-lint"
                 :buffer output
                 :command (append command (list checked))
                 :connection-type 'pipe
                 :noquery t
                 :sentinel
                 (lambda (process _event)
                   (unless (process-live-p process)
                     (unwind-protect
                         ;; Not if it was ended, or is no longer the last one.
                         (when (and (buffer-live-p buffer)
                                    (eq process (buffer-local-value 'tos-lint--process buffer)))
                           (with-current-buffer buffer
                             (setq tos-lint--process nil)
                             (tos-lint--report process checked folder report)))
                       (funcall clean-up)))))))
      (error (funcall clean-up)
             (signal (car err) (cdr err))))))

(defun tos-lint--report (process checked folder report)
  "Tell Flymake by the function REPORT what PROCESS found in the current buffer.
CHECKED is the file that it has read, and FOLDER the one that it ran in."
  (let ((output (with-current-buffer (process-buffer process) (buffer-string)))
        (buffer (current-buffer)))
    (if (and (eq (process-status process) 'exit)
             (memq (process-exit-status process) '(0 1)))
        (let ((default-directory folder))
          (tos-lint--note-summary output)
          (setq tos-lint--last-error nil)
          ;; No :region, or old findings in other files would stay.
          (funcall report
                   (delq nil (mapcar (lambda (finding)
                                       (tos-lint--diagnostic finding checked buffer))
                                     (tos-lint--findings output)))))
      ;; Say it once, not after each key.
      (let ((why (if (string-match "^tos: .*" output) (match-string 0 output)
                   "tos lint was ended")))
        (flymake-log :warning "%s" why)
        (unless (equal why tos-lint--last-error)
          (message "%s" (setq tos-lint--last-error why))))
      (funcall report nil))))

;;;###autoload
(define-minor-mode tos-lint-flymake-mode
  "Check the HolyC in this buffer as you type, with \"tos lint\" and Flymake.
Changes needn't be saved.  Errors in files that this one includes are shown
in these."
  :lighter nil
  (tos-lint--stop)
  (if tos-lint-flymake-mode
      (progn
        (add-hook 'flymake-diagnostic-functions #'tos-lint-flymake nil t)
        (add-hook 'kill-buffer-hook #'tos-lint--stop nil t)
        (if flymake-mode (flymake-start) (flymake-mode 1)))
    (remove-hook 'flymake-diagnostic-functions #'tos-lint-flymake t)
    (remove-hook 'kill-buffer-hook #'tos-lint--stop t)
    (when flymake-mode
      (if (or (remq t flymake-diagnostic-functions)
              (default-value 'flymake-diagnostic-functions))
          (flymake-start)
        (flymake-mode -1)))))

;;;###autoload
(defun tos-lint-flymake-maybe ()
  "Turn on `tos-lint-flymake-mode' if the current buffer visits a HolyC file.
Its name ends in capital letters, as in TempleOS: x.hh is C++.
This is for `find-file-hook'."
  (let ((case-fold-search nil))
    (when (and buffer-file-name
               (string-match-p tos-lint--file-regexp (tos-lint--file))
               (not (file-remote-p buffer-file-name)))
      (tos-lint-flymake-mode))))

;;;; Help

;;;###autoload
(defun tos-lint-help ()
  "Show the options of \"tos lint\"."
  (interactive)
  (let ((text (or (tos-lint--output "help" "lint")
                  (user-error "The program doesn't run: %s" (tos-lint--program)))))
    (with-help-window "*tos-lint help*"
      (princ text))))

;;;###autoload
(defun tos-lint-run-tests ()
  "Run the tests of the linter, which come with the sources of TOS."
  (interactive)
  (let* ((script (or (tos-lint--near "tests/lint.py")
                     (user-error "There is no tests/lint.py beside the program")))
         (default-directory (expand-file-name "../" (file-name-directory script))))
    (compilation-start (format "%s -B tests/lint.py" (or (executable-find "python3") "python3"))
                       nil (lambda (_) "*tos-lint tests*"))))

(defun tos-lint--try ()
  "Check a small file with an error in it, and return what is wrong, or nil."
  (let* ((folder (make-temp-file "tos-lint-" t))
         (file (expand-file-name "Try.HC" folder))
         (options (and tos-lint-tree-directory
                       (list "--tree" (expand-file-name tos-lint-tree-directory)))))
    (unwind-protect
        (with-temp-buffer
          (write-region "I64 a=StrLen(\"x\");\nI64 b=no_such_name;\n" nil file nil 'silent)
          (let ((status (ignore-errors
                          (apply #'call-process (tos-lint--program) nil t nil
                                 "lint" (append options (list file))))))
            (unless (and (eq status 1)
                         (equal (mapcar #'last (tos-lint--findings (buffer-string)))
                                '(("TL418"))))
              (format "status %s: %s" status (string-trim (buffer-string))))))
      (delete-directory folder t))))

;;;###autoload
(defun tos-lint-doctor ()
  "Show what \"tos lint\" and this package use here, and whether it works."
  (interactive)
  (let* ((program (tos-lint--program t))
         (version (tos-lint--output "--version"))
         (rules (and version (ignore-errors (tos-lint--rules))))
         (above (locate-dominating-file default-directory #'tos-lint--tree-p))
         (wrong (and rules (tos-lint--try)))
         (unknown (seq-remove (lambda (id) (ignore-errors (tos-lint--rule id)))
                              (append tos-lint-disabled-rules tos-lint-enabled-rules)))
         (off (seq-remove #'tos-lint--on-p rules))
         (options (tos-lint--options))
         (checked (seq-count (lambda (buffer)
                               (buffer-local-value 'tos-lint-flymake-mode buffer))
                             (buffer-list)))
         (summary (tos-lint--summary))
         (cases (tos-lint--near "tests/lint"))
         (folder default-directory))
    (cl-flet ((line (ok format &rest args)
                (princ (concat (if ok "[ok] " "[!!] ") (apply #'format format args) "\n"))))
      (with-help-window "*tos-lint doctor*"
        (line (not (version< emacs-version "31.1")) "Emacs %s" emacs-version)
        (line program "Program: %s" (or program "none; set `tos-lint-program'"))
        (when program
          (line rules "Version: %s" (cond (rules (string-trim version))
                                          (version "it has no \"tos lint\"")
                                          (t "the program doesn't run"))))
        (cond (tos-lint-tree-directory
               (line (tos-lint--tree-p tos-lint-tree-directory)
                     "TempleOS: %s, from `tos-lint-tree-directory'" tos-lint-tree-directory))
              (above (line t "TempleOS: %s, which this folder is in" above))
              (t (line t "TempleOS: the one that comes with TOS")))
        (when rules
          (line (not wrong) "A check: %s" (or wrong "it finds the error in a small file"))
          (line (not unknown) "Rules: %d, and %s"
                (length rules)
                (if unknown (format "there is no %s" (string-join unknown ", "))
                  (format "off are %s" (or (string-join (mapcar #'car off) ", ") "none")))))
        (line t "Examples of the rules: %s" (or cases "not here"))
        (princ (format "\nIn %s:\n\n" folder))
        (princ (format "  Options       %s\n"
                       (if options (mapconcat #'shell-quote-argument options " ") "none")))
        (princ (format "  Flymake       checks %d buffer%s\n" checked (if (= checked 1) "" "s")))
        (princ (format "  Last check    %s\n" summary))))))

(provide 'tos-lint)
;;; tos-lint.el ends here
