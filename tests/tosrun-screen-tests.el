;;; tosrun-screen-tests.el --- Tests of lisp/tosrun-screen.el  -*- lexical-binding: t; -*-

;; emacs -Q --batch -l lisp/tosrun-screen.el -l tests/tosrun-screen-tests.el \
;;       -f ert-run-tests-batch-and-exit
;;
;; They press keys in a screen that has a pipe for a TOSRUN, and look at
;; what it is sent.

;;; Code:

(require 'ert)
(require 'tosrun-screen)

(defvar tosrun-screen-tests--sent nil "The lines sent to TOSRUN, the last one first.")

(defmacro tosrun-screen-tests--with-screen (&rest body)
  "Do BODY in a screen buffer that is connected."
  (declare (indent 0) (debug t))
  `(let ((buffer (generate-new-buffer "*tosrun-screen*"))
         (cat (make-pipe-process :name "tosrun-screen-test" :buffer nil :noquery t))
         (tosrun-screen-emacs-keys nil)
         (tosrun-screen-passthrough-keys nil)
         (inhibit-message t))
     (unwind-protect
         (cl-letf (((symbol-function 'process-send-string)
                    (lambda (_ line) (push (string-trim line) tosrun-screen-tests--sent))))
           (switch-to-buffer buffer)
           (tosrun-screen-mode)
           (setq tosrun-screen--connection cat
                 tosrun-screen--attached t)
           (tosrun-screen--show)
           (setq tosrun-screen-tests--sent nil)
           ,@body)
       (kill-buffer buffer)
       (when (process-live-p cat) (delete-process cat)))))

(defun tosrun-screen-tests--press (&rest keys)
  "Press KEYS, as for `kbd', and return the keys sent to TOSRUN."
  (setq tosrun-screen-tests--sent nil)
  (dolist (key keys)
    (execute-kbd-macro (kbd key)))
  (seq-filter (lambda (line) (string-match-p "\\`[hcn] " line))
              (reverse tosrun-screen-tests--sent)))

(ert-deftest tosrun-screen-test-plain-keys ()
  "At first TempleOS gets plain keys, whatever minor modes do with them."
  (tosrun-screen-tests--with-screen
    (let ((overriding (make-sparse-keymap)))
      (dolist (key '("a" "<left>" "<escape>" "RET" "<f1>"))
        (define-key overriding (kbd key) #'forward-line))
      (let ((emulation-mode-map-alists (list (list (cons t overriding))))
            (minor-mode-map-alist (list (cons t overriding))))
        (should (equal (tosrun-screen-tests--press "a" "A" "!" "SPC" "<left>" "S-<left>"
                                                "<escape>" "<return>" "<backspace>" "<f1>")
                       '("h a -" "h a S" "h ! -" "h space -" "h left -" "h left S"
                         "h escape -" "h return -" "h backspace -" "h f1 -")))))))

(ert-deftest tosrun-screen-test-modified-keys ()
  "Emacs keeps the keys with Control and Meta that it has a use for."
  (tosrun-screen-tests--with-screen
    (should (eq (key-binding (kbd "C-x o")) 'other-window))
    (should (eq (key-binding (kbd "M-x")) (lookup-key global-map (kbd "M-x"))))
    (should (eq (key-binding (kbd "C-g")) 'keyboard-quit))
    ;; Only of use in text, or nothing.
    (should (equal (tosrun-screen-tests--press "C-a" "C-<left>" "C-M-<f5>")
                   '("h a C" "h left C" "h f5 CM")))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "C-a" #'forward-line "C-c C-z" #'forward-line)))))
      (should (eq (key-binding (kbd "C-a")) 'forward-line))
      (should (eq (key-binding (kbd "C-c C-z")) 'forward-line))
      (should-not (tosrun-screen-tests--press "C-a"))
      (setq tosrun-screen-passthrough-keys '("C-a"))
      (should (equal (tosrun-screen-tests--press "C-a") '("h a C"))))))

(ert-deftest tosrun-screen-test-exceptions ()
  "Plain keys can be kept for Emacs."
  (tosrun-screen-tests--with-screen
    (should (equal (tosrun-screen-tests--press "<f12>") '("h f12 -")))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "<f12>" #'forward-line "<f11>" #'forward-line)))))
      (setq tosrun-screen-emacs-keys '("<f12>"))
      (should (equal (tosrun-screen-tests--press "<f12>" "<f11>") '("h f11 -"))))
    (let ((tosrun-screen-mode-map (copy-keymap tosrun-screen-mode-map)))
      (use-local-map tosrun-screen-mode-map)
      (define-key tosrun-screen-mode-map (kbd "<f9>") #'forward-line)
      (should (eq (key-binding (kbd "<f9>")) 'forward-line)))))

(ert-deftest tosrun-screen-test-emacs-keys ()
  "In the state for Emacs keys, all bindings come first."
  (tosrun-screen-tests--with-screen
    (tosrun-screen-tests--press "C-c C-e")
    (should (eq tosrun-screen--keys 'emacs))
    (let ((minor-mode-map-alist
           (list (cons t (define-keymap "a" #'forward-line "<left>" #'forward-line
                           "RET" #'forward-line)))))
      (should (equal (tosrun-screen-tests--press "a" "b" "<left>" "<right>" "<return>" "<escape>")
                     '("h b -" "h right -" "h escape -"))))
    (tosrun-screen-tests--press "C-c C-e")
    (should (eq tosrun-screen--keys 'temple))))

(ert-deftest tosrun-screen-test-all-keys ()
  "In the state for all keys, TempleOS gets those of Emacs as well."
  (tosrun-screen-tests--with-screen
    (tosrun-screen-tests--press "C-c C-k")
    (should (equal (tosrun-screen-tests--press "C-x" "C-g" "M-x" "C-c" "C-M-a" "C-S-a" "<escape>")
                   '("h x C" "h g C" "h x M" "h c C" "h a CM" "h a CS" "h escape -")))
    (tosrun-screen-tests--press "C-M-e")
    (should (eq tosrun-screen--keys 'temple))
    (should (eq (key-binding (kbd "C-x o")) 'other-window))))

(defvar tosrun-screen-tests--modal nil)
(defvar tosrun-screen-tests--normal nil)
(defvar tosrun-screen-tests--map
  (define-keymap "i" (lambda () (interactive) (setq tosrun-screen-tests--normal nil))
    "a" #'forward-line "<left>" #'forward-line))

(ert-deftest tosrun-screen-test-modal-editing ()
  "The states go along with those of a modal editing package."
  (tosrun-screen-tests--with-screen
    (setq tosrun-screen-tests--modal t
          tosrun-screen-tests--normal t)
    (let* ((tosrun-screen-modal-packages
            `((tosrun-screen-tests--modal
               ,(lambda () tosrun-screen-tests--normal)
               ,(lambda () (setq tosrun-screen-tests--normal t))
               ,(lambda () (setq tosrun-screen-tests--normal nil)))))
           (emulation-mode-map-alists
            `(((tosrun-screen-tests--normal . ,tosrun-screen-tests--map)))))
      ;; Its commands do not come between the keys and TempleOS, also not
      ;; if it takes them already when the screen opens ...
      (run-hooks 'post-command-hook)
      (should (equal (tosrun-screen-tests--press "a" "i" "<left>")
                     '("h a -" "h i -" "h left -")))
      ;; ... but are there for the asking, and TempleOS gets no keys then.
      (tosrun-screen-tests--press "C-c C-e")
      (should tosrun-screen-tests--normal)
      (should (eq (key-binding "a") 'forward-line))
      (should-not (eq (key-binding "b") 'tosrun-screen-input))
      ;; Its key for typing gives them back.
      (should-not (tosrun-screen-tests--press "i"))
      (should (eq tosrun-screen--keys 'temple))
      (should (equal (tosrun-screen-tests--press "i") '("h i -")))
      ;; So does the key of this package, for both.
      (tosrun-screen-tests--press "C-c C-e" "C-c C-e")
      (should-not tosrun-screen-tests--normal)
      (should (eq tosrun-screen--keys 'temple)))))

(ert-deftest tosrun-screen-test-literal ()
  "Keys that are sent for Emacs to keep its own."
  (tosrun-screen-tests--with-screen
    (let ((unread-command-events (list ?\C-x)))
      (setq tosrun-screen-tests--sent nil)
      (call-interactively #'tosrun-screen-send-literal))
    (tosrun-screen-send-control-c)
    (tosrun-screen-menu)
    (should (equal (reverse tosrun-screen-tests--sent) '("c 120 C" "c 99 C" "n super -")))))

(defun tosrun-screen-tests--sockets ()
  "Return the sockets that are there."
  (directory-files temporary-file-directory nil "\\`tosrun-screen-"))

(ert-deftest tosrun-screen-test-socket ()
  "No socket stays when no TOSRUN connects."
  (let ((before (tosrun-screen-tests--sockets))
        (inhibit-message t)
        buffer)
    ;; It can't be started.
    (should-error (tosrun-screen--open '("/no/such/program") "*tosrun-screen*" nil))
    (should (equal (tosrun-screen-tests--sockets) before))
    (should-not (tosrun-screen--buffers))
    ;; It ends at once.
    (setq buffer (tosrun-screen--open '("false") "*tosrun-screen*" nil))
    (with-timeout (10)
      (while (process-live-p (buffer-local-value 'tosrun-screen--process buffer))
        (accept-process-output nil 0.05)))
    (accept-process-output nil 0.05)
    (should (equal (tosrun-screen-tests--sockets) before))
    (kill-buffer buffer)
    ;; Emacs ends first.
    (setq buffer (tosrun-screen--open '("sleep" "20") "*tosrun-screen*" nil))
    (should (= (length (tosrun-screen-tests--sockets)) (1+ (length before))))
    (run-hooks 'kill-emacs-hook)
    (should (equal (tosrun-screen-tests--sockets) before))
    (delete-process (buffer-local-value 'tosrun-screen--process buffer))
    (kill-buffer buffer)
    (should-not (memq #'tosrun-screen--exit kill-emacs-hook))))

(ert-deftest tosrun-screen-test-frames ()
  "Frames are taken apart as they come, and the newest one is kept."
  (tosrun-screen-tests--with-screen
    (let* ((png (concat (unibyte-string #x89 ?P ?N ?G 13 10 26 10 0 0 0 13 ?I ?H ?D ?R
                                        0 0 4 30 0 0 1 224)
                        "F 7\nmore"))
           (frame (format "F %d\n%s" (length png) png))
           (process tosrun-screen--connection)
           shown)
      (process-put process 'tosrun-screen-buffer (current-buffer))
      (cl-letf (((symbol-function 'tosrun-screen--show)
                 (lambda () (push tosrun-screen--frame shown))))
        (dolist (byte (append frame nil))
          (tosrun-screen--filter process (unibyte-string byte)))
        (should (equal shown (list png)))
        (tosrun-screen--filter process (concat frame frame "F 3\nab"))
        (should (equal shown (list png png)))
        (tosrun-screen--filter process "c")
        (should (equal (car shown) "abc"))
        (should (equal (tosrun-screen--png-size png) '(1054 . 480)))))))

(provide 'tosrun-screen-tests)
;;; tosrun-screen-tests.el ends here
