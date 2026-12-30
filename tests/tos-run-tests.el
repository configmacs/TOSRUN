;;; tos-run-tests.el --- Tests of lisp/tos-run.el  -*- lexical-binding: t; -*-

;; emacs -Q --batch -l lisp/tos-run.el -l tests/tos-run-tests.el \
;;       -f ert-run-tests-batch-and-exit
;;
;; They press keys in a screen that has a pipe for a TOS, and look at
;; what it is sent.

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

(defun tos-run-tests--sockets ()
  "Return the sockets that are there."
  (directory-files temporary-file-directory nil "\\`tos-run-"))

(ert-deftest tos-run-test-socket ()
  "No socket stays when no TOS connects."
  (let ((before (tos-run-tests--sockets))
        (inhibit-message t)
        buffer)
    ;; It can't be started.
    (should-error (tos-run--open '("/no/such/program") "*tos-run*" nil))
    (should (equal (tos-run-tests--sockets) before))
    (should-not (tos-run--buffers))
    ;; It ends at once.
    (setq buffer (tos-run--open '("false") "*tos-run*" nil))
    (with-timeout (10)
      (while (process-live-p (buffer-local-value 'tos-run--process buffer))
        (accept-process-output nil 0.05)))
    (accept-process-output nil 0.05)
    (should (equal (tos-run-tests--sockets) before))
    (kill-buffer buffer)
    ;; Emacs ends first.
    (setq buffer (tos-run--open '("sleep" "20") "*tos-run*" nil))
    (should (= (length (tos-run-tests--sockets)) (1+ (length before))))
    (run-hooks 'kill-emacs-hook)
    (should (equal (tos-run-tests--sockets) before))
    (delete-process (buffer-local-value 'tos-run--process buffer))
    (kill-buffer buffer)
    (should-not (memq #'tos-run--exit kill-emacs-hook))))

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

(provide 'tos-run-tests)
;;; tos-run-tests.el ends here
