;;; tos-run-tests.el --- Tests of lisp/tos-run.el  -*- lexical-binding: t; -*-

;; emacs -Q --batch -l lisp/tos-run.el -l tests/tos-run-tests.el \
;;       -f ert-run-tests-batch-and-exit
;;
;; Most press keys in a screen that has a pipe for a TOS, and look at what
;; it is sent.  The last ones need a real TOS.  They run only if the
;; variable TOS_ROOT names a folder with a C: for them: tests/cli.py does it.

;;; Code:

(require 'ert)
(require 'tos-run)

(defvar tos-run-tests--sent nil "The lines sent to TOS, the last one first.")

(defmacro tos-run-tests--with-screen (&rest body)
  "Do BODY in a screen buffer that is connected."
  (declare (indent 0) (debug t))
  `(let ((buffer (generate-new-buffer "*tos-run*"))
         (cat (make-pipe-process :name "tos-run-test" :buffer nil :noquery t))
         (tos-run-emacs-keys nil)
         (tos-run-passthrough-keys nil)
         (inhibit-message t))
     (unwind-protect
         (cl-letf (((symbol-function 'process-send-string)
                    (lambda (_ line) (push (string-trim line) tos-run-tests--sent))))
           (switch-to-buffer buffer)
           (tos-run-mode)
           (setq tos-run--connection cat
                 tos-run--attached t)
           (tos-run--show)
           (setq tos-run-tests--sent nil)
           ,@body)
       (kill-buffer buffer)
       (when (process-live-p cat) (delete-process cat)))))

(defun tos-run-tests--press (&rest keys)
  "Press KEYS, as for `kbd', and return the keys sent to TOS."
  (setq tos-run-tests--sent nil)
  (dolist (key keys)
    (execute-kbd-macro (kbd key)))
  (seq-filter (lambda (line) (string-match-p "\\`[hcn] " line))
              (reverse tos-run-tests--sent)))

(ert-deftest tos-run-test-plain-keys ()
  "At first TempleOS gets plain keys, whatever minor modes do with them."
  (tos-run-tests--with-screen
    (let ((overriding (make-sparse-keymap)))
      (dolist (key '("a" "<left>" "<escape>" "RET" "<f1>"))
        (define-key overriding (kbd key) #'forward-line))
      (let ((emulation-mode-map-alists (list (list (cons t overriding))))
            (minor-mode-map-alist (list (cons t overriding))))
        (should (equal (tos-run-tests--press "a" "A" "!" "SPC" "<left>" "S-<left>"
                                             "<escape>" "<return>" "<backspace>" "<f1>")
                       '("h a -" "h a S" "h ! -" "h space -" "h left -" "h left S"
                         "h escape -" "h return -" "h backspace -" "h f1 -")))))))

(ert-deftest tos-run-test-modified-keys ()
  "Emacs keeps the keys with Control and Meta that it has a use for."
  (tos-run-tests--with-screen
    (should (eq (key-binding (kbd "C-x o")) 'other-window))
    (should (eq (key-binding (kbd "M-x")) (lookup-key global-map (kbd "M-x"))))
    (should (eq (key-binding (kbd "C-g")) 'keyboard-quit))
    ;; Only of use in text, or nothing.
    (should (equal (tos-run-tests--press "C-a" "C-<left>" "C-M-<f5>")
                   '("h a C" "h left C" "h f5 CM")))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "C-a" #'forward-line "C-c C-z" #'forward-line)))))
      (should (eq (key-binding (kbd "C-a")) 'forward-line))
      (should (eq (key-binding (kbd "C-c C-z")) 'forward-line))
      (should-not (tos-run-tests--press "C-a"))
      (setq tos-run-passthrough-keys '("C-a"))
      (should (equal (tos-run-tests--press "C-a") '("h a C"))))))

(ert-deftest tos-run-test-exceptions ()
  "Plain keys can be kept for Emacs."
  (tos-run-tests--with-screen
    (should (equal (tos-run-tests--press "<f12>") '("h f12 -")))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "<f12>" #'forward-line "<f11>" #'forward-line)))))
      (setq tos-run-emacs-keys '("<f12>"))
      (should (equal (tos-run-tests--press "<f12>" "<f11>") '("h f11 -"))))
    (let ((tos-run-mode-map (copy-keymap tos-run-mode-map)))
      (use-local-map tos-run-mode-map)
      (define-key tos-run-mode-map (kbd "<f9>") #'forward-line)
      (should (eq (key-binding (kbd "<f9>")) 'forward-line)))))

(ert-deftest tos-run-test-emacs-keys ()
  "In the state for Emacs keys, all bindings come first."
  (tos-run-tests--with-screen
    (tos-run-tests--press "C-c C-e")
    (should (eq tos-run--keys 'emacs))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "a" #'forward-line "<left>" #'forward-line
                           "RET" #'forward-line)))))
      (should (equal (tos-run-tests--press "a" "b" "<left>" "<right>" "<return>" "<escape>")
                     '("h b -" "h right -" "h escape -"))))
    (tos-run-tests--press "C-c C-e")
    (should (eq tos-run--keys 'temple))))

(ert-deftest tos-run-test-all-keys ()
  "In the state for all keys, TempleOS gets those of Emacs as well."
  (tos-run-tests--with-screen
    (tos-run-tests--press "C-c C-k")
    (should (equal (tos-run-tests--press "C-x" "C-g" "M-x" "C-c" "C-M-a" "C-S-a" "<escape>")
                   '("h x C" "h g C" "h x M" "h c C" "h a CM" "h a CS" "h escape -")))
    (tos-run-tests--press "C-M-e")
    (should (eq tos-run--keys 'temple))
    (should (eq (key-binding (kbd "C-x o")) 'other-window))))

(defvar tos-run-tests--modal nil)
(defvar tos-run-tests--normal nil)
(defvar tos-run-tests--map
  (define-keymap "i" (lambda () (interactive) (setq tos-run-tests--normal nil))
    "a" #'forward-line "<left>" #'forward-line))

(ert-deftest tos-run-test-modal-editing ()
  "The states go along with those of a modal editing package."
  (tos-run-tests--with-screen
    (setq tos-run-tests--modal t
          tos-run-tests--normal t)
    (let* ((tos-run-modal-packages
            `((tos-run-tests--modal
               ,(lambda () tos-run-tests--normal)
               ,(lambda () (setq tos-run-tests--normal t))
               ,(lambda () (setq tos-run-tests--normal nil)))))
           (emulation-mode-map-alists
            `(((tos-run-tests--normal . ,tos-run-tests--map)))))
      ;; Its commands do not come between the keys and TempleOS, also not
      ;; if it takes them already when the screen opens ...
      (run-hooks 'post-command-hook)
      (should (equal (tos-run-tests--press "a" "i" "<left>")
                     '("h a -" "h i -" "h left -")))
      ;; ... but are there for the asking, and TempleOS gets no keys then.
      (tos-run-tests--press "C-c C-e")
      (should tos-run-tests--normal)
      (should (eq (key-binding "a") 'forward-line))
      (should-not (eq (key-binding "b") 'tos-run-input))
      ;; Its key for typing gives them back.
      (should-not (tos-run-tests--press "i"))
      (should (eq tos-run--keys 'temple))
      (should (equal (tos-run-tests--press "i") '("h i -")))
      ;; So does the key of this package, for both.
      (tos-run-tests--press "C-c C-e" "C-c C-e")
      (should-not tos-run-tests--normal)
      (should (eq tos-run--keys 'temple)))))

(ert-deftest tos-run-test-literal ()
  "Keys that are sent for Emacs to keep its own."
  (tos-run-tests--with-screen
    (let ((unread-command-events (list ?\C-x)))
      (setq tos-run-tests--sent nil)
      (call-interactively #'tos-run-send-literal))
    (tos-run-send-control-c)
    (tos-run-menu)
    (should (equal (reverse tos-run-tests--sent) '("c 120 C" "c 99 C" "n super -")))))

(defmacro tos-run-tests--with-folder (&rest body)
  "Do BODY with a folder of its own for temporary files, and quietly."
  (declare (indent 0) (debug t))
  `(let ((temporary-file-directory
          (file-name-as-directory (make-temp-file "tos-tests-" t)))
         (inhibit-message t)
         (tos-run-program nil)
         (tos-run-arguments nil)
         (kill-buffer-query-functions nil))
     (unwind-protect (progn ,@body)
       (mapc #'kill-buffer (tos-run--buffers))
       (delete-directory temporary-file-directory t))))

(defun tos-run-tests--until (what &optional secs)
  "Wait until the function WHAT returns non-nil, SECS at most, and return that."
  (let ((end (+ (float-time) (or secs 10)))
        value)
    (while (not (or (setq value (funcall what)) (> (float-time) end)))
      (accept-process-output nil 0.02))
    (or value (error "It does not happen"))))

(defun tos-run-tests--sockets ()
  "Return the folders of sockets that are there."
  (directory-files temporary-file-directory t "\\`tos-run-"))

(ert-deftest tos-run-test-socket ()
  "No socket stays when no TOS connects."
  (tos-run-tests--with-folder
    ;; It can't be started.
    (should-error (tos-run-start '("/no/such/program")))
    (should-not (tos-run-tests--sockets))
    (should-not (tos-run--buffers))
    ;; It ends at once.
    (let ((buffer (tos-run-start '("false"))))
      (should (= (file-modes (car (tos-run-tests--sockets))) #o700))
      (tos-run-tests--until (lambda () (not (tos-run-tests--sockets))))
      (with-current-buffer buffer
        (should (equal (tos-run--mode-line) ":ended")))
      (kill-buffer buffer))
    ;; Emacs ends first.
    (let ((buffer (tos-run-start '("sh" "-c" "exec sleep 20"))))
      (should (= (length (tos-run-tests--sockets)) 1))
      (run-hooks 'kill-emacs-hook)
      (should-not (tos-run-tests--sockets))
      (delete-process (buffer-local-value 'tos-run--process buffer))
      (kill-buffer buffer))
    (should-not (memq #'tos-run--exit kill-emacs-hook))))

(defun tos-run-tests--program (text)
  "Make a program that prints TEXT, and notes its arguments in the file \"args\"."
  (let ((file (expand-file-name "program" temporary-file-directory)))
    (with-temp-file file
      (insert "#!/bin/sh\nfor a; do printf '%s\\n' \"$a\"; done >\"$(dirname \"$0\")/args\"\n"
              "cat <<'END'\n" text "END\n"))
    (set-file-modes file #o700)
    file))

(defun tos-run-tests--arguments (function &rest arguments)
  "Return what FUNCTION with ARGUMENTS gives the program.
SOCKET stands for the name of the socket."
  (let* ((buffer (apply function arguments))
         (socket (car (directory-files (car (tos-run-tests--sockets)) t "\\`s"))))
    (tos-run-tests--until
     (lambda () (not (process-live-p (buffer-local-value 'tos-run--process buffer)))))
    (kill-buffer buffer)
    (with-temp-buffer
      (insert-file-contents (expand-file-name "args" temporary-file-directory))
      (mapcar (lambda (line) (if (equal line socket) "SOCKET" line))
              (split-string (buffer-string) "\n" t)))))

(ert-deftest tos-run-test-command-line ()
  "What TOS is told to do."
  (tos-run-tests--with-folder
    (let ((program (tos-run-tests--program
                    "ID   PID  UP  SCREEN  RUNS\nab   12  0:00:07  none  Game.HC\n")))
      (setq tos-run-program program)
      (should (equal (tos-run-tests--arguments #'tos-run)
                     '("run" "--emacs-socket" "SOCKET")))
      (setq tos-run-arguments '("--light" "--mount" "~/x"))
      (should (equal (tos-run-tests--arguments #'tos-run '("--" "-a.HC"))
                     `("run" "--emacs-socket" "SOCKET" "--light" "--mount"
                       ,(expand-file-name "~/x") "--" "-a.HC")))
      ;; A prefix argument asks for more.
      (cl-letf (((symbol-function 'read-string) (lambda (&rest _) "-e \"\\\"Hi\\\";\" X.HC")))
        (let ((current-prefix-arg '(4)))
          (should (equal (tos-run-tests--arguments #'call-interactively #'tos-run)
                         `("run" "--emacs-socket" "SOCKET" "--light" "--mount"
                           ,(expand-file-name "~/x") "-e" "\"Hi\";" "X.HC")))))
      ;; A whole command.
      (should (equal (tos-run-tests--arguments #'tos-run-start (list program "run" "X.HC"))
                     '("run" "X.HC" "--emacs-socket" "SOCKET")))
      (should (equal (tos-run-tests--arguments
                      #'tos-run-start (list program "start" 'socket "--" "X.HC"))
                     '("start" "--emacs-socket" "SOCKET" "--" "X.HC")))
      ;; One that runs.
      (should (equal (tos-run--instances) '(("ab" . "0:00:07  none  Game.HC"))))
      (should (equal (tos-run-tests--arguments #'call-interactively #'tos-run-attach)
                     '("send" "ab" "--emacs-socket" "SOCKET"))))
    (setq tos-run-program (tos-run-tests--program "ID PID UP SCREEN RUNS\n"))
    (should-error (call-interactively #'tos-run-attach) :type 'user-error)))

(ert-deftest tos-run-test-program ()
  "Where the program is looked for."
  (tos-run-tests--with-folder
    (let* ((lisp (expand-file-name "lisp/" temporary-file-directory))
           (bin (expand-file-name "bin/" temporary-file-directory))
           (built (expand-file-name "tos" temporary-file-directory))
           (tos-run--directory lisp)
           (exec-path (list bin)))
      (make-directory lisp)
      (make-directory bin)
      (should-error (tos-run--program) :type 'user-error)
      (let ((installed (expand-file-name "tos" bin)))
        (dolist (file (list installed built))
          (write-region "" nil file))
        (set-file-modes installed #o700)
        (should (equal (tos-run--program) installed))        ; the other one can't run
        (set-file-modes built #o700)
        (should (equal (tos-run--program) built))
        (setq tos-run-program installed)
        (should (equal (tos-run--program) installed))
        (setq tos-run-program "tos")
        (should (equal (tos-run--program) installed))
        (setq tos-run-program "tos-2")
        (should-error (tos-run--program) :type 'user-error)))))

(defun tos-run-tests--png (width height)
  "Return the start of a PNG picture, WIDTH by HEIGHT, both below 256."
  (concat (unibyte-string #x89 ?P ?N ?G 13 10 26 10 0 0 0 13 ?I ?H ?D ?R)
          (unibyte-string 0 0 0 width 0 0 0 height)))

(ert-deftest tos-run-test-connect-again ()
  "A TOS that connects once more, as after a Reboot(), is shown again."
  (tos-run-tests--with-folder
    (let* ((buffer (tos-run-start '("sh" "-c" "exec sleep 20")))
           (socket (car (directory-files (car (tos-run-tests--sockets)) t "\\`s")))
           (connect (lambda ()
                      (make-network-process :name "tos-test" :family 'local :noquery t
                                            :service socket :coding 'binary)))
           (one (funcall connect))
           (png (tos-run-tests--png 7 9)))
      (with-current-buffer buffer
        (should (equal (tos-run--mode-line) ":start"))
        (tos-run-tests--until #'tos-run--live-p)
        ;; It ends in the middle of a frame.
        (process-send-string one (format "F %d\n%sF 10\n123" (length png) png))
        (tos-run-tests--until (lambda () (equal tos-run--size '(7 . 9))))
        (delete-process one)
        (tos-run-tests--until (lambda () (not (tos-run--live-p))))
        (should (equal (tos-run--mode-line) ":start"))
        (setq one (funcall connect)
              png (tos-run-tests--png 8 6))
        (tos-run-tests--until #'tos-run--live-p)
        (process-send-string one (format "F %d\n%s" (length png) png))
        (tos-run-tests--until (lambda () (equal tos-run--size '(8 . 6))))
        (delete-process one)
        (tos-run-tests--until (lambda () (not (tos-run--live-p))))
        (delete-process tos-run--process))
      (kill-buffer buffer))))

(ert-deftest tos-run-test-frames ()
  "Frames are taken apart as they come, and the newest one is kept."
  (tos-run-tests--with-screen
    (let* ((png (concat (unibyte-string #x89 ?P ?N ?G 13 10 26 10 0 0 0 13 ?I ?H ?D ?R
                                        0 0 4 30 0 0 1 224)
                        "F 7\nmore"))
           (frame (format "F %d\n%s" (length png) png))
           (process tos-run--connection)
           shown)
      (process-put process 'tos-run-buffer (current-buffer))
      (cl-letf (((symbol-function 'tos-run--show)
                 (lambda () (push tos-run--frame shown))))
        (dolist (byte (append frame nil))
          (tos-run--filter process (unibyte-string byte)))
        (should (equal shown (list png)))
        (tos-run--filter process (concat frame frame "F 3\nab"))
        (should (equal shown (list png png)))
        (tos-run--filter process "c")
        (should (equal (car shown) "abc"))
        (should (equal (tos-run--png-size png) '(1054 . 480)))))))

(ert-deftest tos-run-test-text ()
  "Where Emacs can't show images, there is a sentence in their place."
  (tos-run-tests--with-screen
    (should (equal (buffer-string) " "))
    (setq tos-run--frame (tos-run-tests--png 9 9))
    (tos-run--show)
    (should (equal (buffer-substring-no-properties 1 (point-max)) tos-run--no-image))
    (should (eq (car (get-text-property (1- (point-max)) 'display)) 'image))))

;;;; With a real TOS

(defun tos-run-tests--send (id &rest arguments)
  "Return the text that tos send ID ARGUMENTS prints."
  (string-join (apply #'process-lines (tos-run--program) "send" id arguments) "\n"))

(defun tos-run-tests--type (keys)
  "Press KEYS, a string for `kbd', with a little time for each."
  (dolist (key (split-string keys))
    (execute-kbd-macro (kbd key))
    (accept-process-output nil 0.03)))

(ert-deftest tos-run-test-tos ()
  "A TempleOS in a buffer: its frames, keys, Reboot() and end."
  (skip-unless (getenv "TOS_ROOT"))
  (tos-run-tests--with-folder
    (let* ((buffer (tos-run))
           (process (buffer-local-value 'tos-run--process buffer))
           first id)
      (with-current-buffer buffer
        (should (equal (tos-run--mode-line) ":start"))
        (tos-run-tests--until (lambda () (and (tos-run--live-p) tos-run--frame)))
        (should (equal tos-run--size '(640 . 480)))
        (should (string-search "[TempleOS keys]" (tos-run--mode-line)))
        (setq id (caar (tos-run--instances)))
        (tos-run-tests--send id "--wait" "0.5")
        (tos-run-tests--type "I 6 4 SPC v = 6 * 7 ;")
        (tos-run-tests--until
         (lambda () (string-search "v=6*7;" (tos-run-tests--send id "--screen"))))
        (tos-run-set-view '(0 0 320 200))
        (tos-run-tests--until (lambda () (equal tos-run--size '(320 . 200))))
        ;; It is back after a Reboot(), with the same view.
        (setq first tos-run--connection)
        (tos-run-tests--type "<return> R e b o o t ; <return>")
        (tos-run-tests--until (lambda () (not (eq first tos-run--connection))))
        (should (process-live-p process))
        (setq tos-run--frame nil)
        (tos-run-tests--until (lambda () (and tos-run--frame (equal tos-run--size '(320 . 200)))))
        (should-not (string-search "v=6*7;" (tos-run-tests--send id "--screen"))))
      ;; It ends with its buffer.
      (kill-buffer buffer)
      (tos-run-tests--until (lambda () (not (process-live-p process))))
      (should (zerop (process-exit-status process)))
      (should-not (tos-run--instances))
      (should-not (tos-run-tests--sockets)))))

(ert-deftest tos-run-test-attach ()
  "A TempleOS that runs already, and goes on without its buffer."
  (skip-unless (getenv "TOS_ROOT"))
  (tos-run-tests--with-folder
    (process-lines (tos-run--program) "start" "--id" "back")
    (let ((buffer (call-interactively #'tos-run-attach)))
      (with-current-buffer buffer
        (should (equal (buffer-name) "*tos-run back*"))
        (tos-run-tests--until (lambda () (and (tos-run--live-p) tos-run--frame)))
        (should (string-match-p "attached" (cdr (assoc "back" (tos-run--instances)))))
        ;; It is shown again after a Reboot().
        (setq tos-run--since 0)
        (let ((first tos-run--connection))
          (ignore-errors (tos-run-tests--send "back" "-e" "Reboot;"))
          (tos-run-tests--until (lambda () (and (tos-run--live-p)
                                                (not (eq first tos-run--connection)))))))
      (kill-buffer buffer)
      (tos-run-tests--until
       (lambda () (string-match-p "none" (cdr (assoc "back" (tos-run--instances))))))
      ;; When it ends, that is said, and nobody listens any more.
      (setq buffer (tos-run-attach "back"))
      (with-current-buffer buffer
        (tos-run-tests--until #'tos-run--live-p)
        (setq tos-run--since 0)
        (process-lines (tos-run--program) "stop" "back")
        (tos-run-tests--until (lambda () (not (tos-run-tests--sockets))))
        (should (equal (tos-run--mode-line) ":ended"))))
    ;; One that is started for a buffer, but in the background.
    (let ((buffer (tos-run-start (list (tos-run--program) "start" "--id" "fore"))))
      (with-current-buffer buffer
        (tos-run-tests--until (lambda () (and tos-run--frame (not (process-live-p tos-run--process))))))
      (kill-buffer buffer)
      (tos-run-tests--until
       (lambda () (string-match-p "none" (cdr (assoc "fore" (tos-run--instances))))))
      (process-lines (tos-run--program) "stop" "fore"))))

(provide 'tos-run-tests)
;;; tos-run-tests.el ends here
