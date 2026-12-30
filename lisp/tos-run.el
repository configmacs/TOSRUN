;;; tos-run.el --- The TempleOS screen of TOS in an Emacs buffer  -*- lexical-binding: t; -*-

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
;; Keywords: processes, multimedia

;;; Commentary:

;; TOS runs TempleOS on Linux.  This package shows the screen of a TOS in
;; an Emacs buffer, and sends the keyboard and the mouse back to it.
;;
;;   M-x tos-run            start TempleOS in a buffer
;;   C-u M-x tos-run        the same, with more options of "tos run"
;;   M-x tos-run-attach     show one that runs already (tos list)
;;
;; The package is this one file.  To use it, put it, or the folder it is
;; in, on your `load-path', and write in your init file:
;;
;;   (autoload 'tos-run "tos-run" "TempleOS in a buffer." t)
;;   (autoload 'tos-run-attach "tos-run" "Show a TOS that runs." t)
;;
;; The program is the "tos" in the folder above this file, if there is
;; one, or else that in the variable `exec-path'; `tos-run-program' can
;; name another.  When you kill the buffer, a TempleOS that was started
;; for it ends, and one that was there before goes on.
;;
;; Who gets the keys?  There are three states; the mode line shows the
;; one that a screen is in, and a click there changes it.
;;
;; TempleOS keys, at the start.  Keys without Control and Meta go to
;;   TempleOS: letters, arrows, <escape>, <f1> and so on, whatever minor
;;   modes and modal editing packages make of them elsewhere.  A key is
;;   down in TempleOS for as long as you hold it, and so are Shift,
;;   Control and Alt, so games can be played.  Keys with Control or Meta
;;   that Emacs has a use for work as everywhere: C-x, C-h, M-x, window
;;   commands, leader keys.  TempleOS gets those that nothing is bound
;;   to, or only a command for editing text (see
;;   `tos-run-passthrough-commands').
;;
;; Emacs keys, with C-c C-e.  All key bindings work as in other buffers,
;;   those of modal editing packages as well.  Evil, God mode, Xah Fly
;;   Keys, Boon and Meow go to their command state along with it, where
;;   TempleOS gets no keys; the key that goes back to typing there, such
;;   as i in Evil, gives them back to TempleOS, and so does another
;;   C-c C-e.  Without such a package, TempleOS gets the keys that nothing
;;   is bound to.
;;
;; All keys, with C-c C-k.  TempleOS gets every key but C-M-e, which goes
;;   back to the first state.
;;
;; Also: C-c C-q sends the next key to TempleOS, whatever it is; C-c C-c
;; sends C-c; C-c C-w is TempleOS's Windows key, for its menu; C-c C-v
;; shows more or less of TempleOS's canvas (see `tos-run-view').
;; To keep a plain key for Emacs, bind it in `tos-run-mode-map', or
;; name it in `tos-run-emacs-keys' if it is bound already.
;;
;; Emacs is not told when a key comes up.  On X (and in an Emacs for X
;; under Wayland) TOS asks the X server.  Elsewhere a key is down for a
;; moment, and then as long as it repeats.
;;
;; The protocol is described in source/host/front.c of TOS.

;;; Code:

(require 'seq)
(require 'subr-x)

(defgroup tos-run nil
  "The TempleOS screen of TOS in an Emacs buffer."
  :group 'applications
  :prefix "tos-run-")

(defcustom tos-run-program nil
  "The TOS program.
If nil, it is the one that TOS's build.sh makes, in the folder above
that of this file, or else the \"tos\" in the variable `exec-path'."
  :type '(choice (const :tag "Find it" nil) file))

(defcustom tos-run-arguments nil
  "Options of \"tos run\" for each TOS that `tos-run' starts.
For example (\"--mount\" \"~/HolyC\").  \"tos help run\" lists them."
  :type '(repeat string))

(defcustom tos-run-view nil
  "The part of TempleOS's canvas that a screen shows.
The canvas has no end; TempleOS's own screen is the 640x480 pixels
from (0,0), and programs can draw beside it.  This is one of:
nil           TempleOS's screen;
`fit'         that, and as much around it as the window has room for;
\(X Y W H)     the W by H pixels from (X,Y).
\\[tos-run-set-view] changes it for one screen."
  :type '(choice (const :tag "TempleOS's screen" nil)
                 (const :tag "As much as the window has room for" fit)
                 (list :tag "Pixels" (integer :tag "X") (integer :tag "Y")
                       (integer :tag "Width") (integer :tag "Height"))))

(defcustom tos-run-scale 'fit
  "Size of the picture.
`fit' is as large as the window allows, `fit-integer' the largest whole
multiple of its pixels that fits, and a number is that many times its size."
  :type '(choice (const :tag "As large as fits" fit)
                 (const :tag "Whole multiple that fits" fit-integer)
                 number))

(defcustom tos-run-passthrough-commands
  '(self-insert-command newline electric-newline-and-maybe-indent
    delete-backward-char backward-delete-char-untabify delete-forward-char
    delete-char kill-line open-line transpose-chars quoted-insert
    indent-for-tab-command overwrite-mode
    previous-line next-line forward-char backward-char left-char right-char
    move-beginning-of-line move-end-of-line beginning-of-line end-of-line
    scroll-up-command scroll-down-command recenter-top-bottom
    left-word right-word forward-word backward-word
    beginning-of-buffer end-of-buffer backward-paragraph forward-paragraph
    isearch-forward isearch-backward
    evil-ret evil-copy-from-above evil-copy-from-below
    evil-shift-left-line evil-shift-right-line evil-delete-backward-word
    evil-delete-backward-char-and-join evil-paste-last-insertion
    evil-paste-from-register evil-insert-digraph
    evil-complete-next evil-complete-previous
    evil-complete-next-line evil-complete-previous-line)
  "Commands whose keys go to TempleOS, with and without Control.
They edit text, or move in it, which is of no use in a screen."
  :type '(repeat function))

(defcustom tos-run-emacs-keys nil
  "Keys that Emacs keeps in the state where TempleOS gets plain keys.
For example (\"<f12>\")."
  :type '(repeat key))

(defcustom tos-run-passthrough-keys nil
  "Keys that TempleOS gets although Emacs has a use for them.
That is so in the state where TempleOS gets plain keys.  Each is written as
for `kbd', in a list of strings."
  :type '(repeat key))

(defcustom tos-run-hide-pointer t
  "If non-nil hide the mouse pointer over the screen.
TempleOS draws a pointer of its own.  This needs Emacs 29 or later
on X; it works by making the busy (hourglass) pointer invisible
while a screen buffer exists, so the busy pointer is not shown then."
  :type 'boolean)

;;;; State, all buffer-local in the screen buffer

(defvar-local tos-run--folder nil "The folder of the socket.")
(defvar-local tos-run--server nil "The process listening on the socket.")
(defvar-local tos-run--connection nil "The connection from TOS.")
(defvar-local tos-run--since 0 "When that connection was made.")
(defvar-local tos-run--command nil
  "The command that has a TOS connect to the socket.")
(defvar-local tos-run--process nil "The process of that command.")
(defvar-local tos-run--attached nil
  "Non-nil if TOS runs on without this screen.
It is `send' if the command only tells it to connect.")
(defvar-local tos-run--pending "" "Bytes from TOS not used yet.")
(defvar-local tos-run--frame nil "The PNG data of the last frame.")
(defvar-local tos-run--size '(640 . 480)
  "The (WIDTH . HEIGHT) of the last frame.")
(defvar-local tos-run--image nil "The image shown.")
(defvar-local tos-run--scale 1.0 "The scale of the image shown.")
(defvar-local tos-run--margin '(0 . 0)
  "The (X . Y) margin in pixels that centers the image shown.")
(defvar-local tos-run--layout nil
  "The (WIDTH . HEIGHT) of the window the image was laid out for.")
(defvar-local tos-run--buttons 0 "Mouse buttons held, as TOS bits.")
(defvar-local tos-run--mouse-at '(0 . 0) "Where the mouse was last.")
(defvar-local tos-run--keys 'temple
  "Who gets the keys: `temple', `emacs' or `all'.")
(defvar-local tos-run--commanding 'unknown
  "Whether plain keys were a modal package's before the current command.")
(defvar-local tos-run--keyboard (list nil)
  "What TOS was last told of the keyboard: (HERE . DISPLAY).")

(defun tos-run--live-p ()
  "Return non-nil if TOS shows its screen in the current buffer."
  (process-live-p tos-run--connection))

(defun tos-run--buffers ()
  "Return the live screen buffers."
  (seq-filter (lambda (buffer)
                (eq (buffer-local-value 'major-mode buffer) 'tos-run-mode))
              (buffer-list)))

(defun tos-run--send (format &rest args)
  "Send TOS a line, FORMAT with ARGS."
  (when (tos-run--live-p)
    ;; If it has just ended, the sentinel will tell.
    (ignore-errors
      (process-send-string tos-run--connection
                           (concat (apply #'format format args) "\n")))))

;;;; Frames

(defun tos-run--window ()
  "Return a window showing the current buffer, or nil."
  (get-buffer-window (current-buffer) t))

(defun tos-run--window-size ()
  "Return the (WIDTH . HEIGHT) in pixels the image may use in its window.
Emacs clips whatever reaches into the last character width of a
line (fringe or not), so that much is left out of the width."
  (when-let* ((window (tos-run--window)))
    (cons (- (window-body-width window t)
             (frame-char-width (window-frame window)))
          (- (window-body-height window t) 2))))

(defun tos-run--compute-scale (room)
  "Return the scale for a picture in ROOM, a (WIDTH . HEIGHT) or nil."
  (cond ((numberp tos-run-scale) (float tos-run-scale))
        ((not room) tos-run--scale)
        (t (let ((s (min (/ (float (car room)) (car tos-run--size))
                         (/ (float (cdr room)) (cdr tos-run--size)))))
             (if (eq tos-run-scale 'fit-integer)
                 (float (max 1 (floor s)))
               (max 0.1 s))))))

(defun tos-run--compute-margin (room)
  "Return the (X . Y) margin that centers the image in ROOM."
  (if (not room)
      tos-run--margin
    (cons (max 0 (/ (- (car room) (ceiling (* (car tos-run--size)
                                              tos-run--scale)))
                    2))
          (max 0 (/ (- (cdr room) (ceiling (* (cdr tos-run--size)
                                              tos-run--scale)))
                    2)))))

(defun tos-run--pointer-shape ()
  "Return the mouse pointer shape to use over the screen."
  (if tos-run-hide-pointer 'hourglass 'arrow))

(defun tos-run--png-size (png)
  "Return the (WIDTH . HEIGHT) that the header of PNG, a string, tells."
  (let ((number (lambda (at)
                  (seq-reduce (lambda (n byte) (+ (* n 256) byte))
                              (substring png at (+ at 4)) 0))))
    (cons (funcall number 16) (funcall number 20))))

(defconst tos-run--no-image
  "The screen of TempleOS is a picture, and this frame shows only text."
  "The text of a screen where Emacs can't show images.")

(defun tos-run--show ()
  "Show the last frame in the current buffer, centered in its window."
  (let ((old tos-run--image)
        (room (tos-run--window-size))
        text)
    (setq tos-run--layout room)
    (when tos-run--frame
      (setq tos-run--size (tos-run--png-size tos-run--frame)
            tos-run--scale (tos-run--compute-scale room)
            tos-run--margin (tos-run--compute-margin room)
            tos-run--image (create-image tos-run--frame 'png t
                                         ;; Only a vertical margin: a
                                         ;; side margin makes Emacs clip
                                         ;; the right of the image.
                                         :margin (cons 0 (cdr tos-run--margin))
                                         :scale tos-run--scale
                                         :transform-smoothing nil
                                         :pointer (tos-run--pointer-shape))))
    ;; The image takes the place of the text; the left margin is a
    ;; `line-prefix' space (none when 0: even a zero-width one clips the
    ;; image).
    (setq text (if tos-run--image tos-run--no-image " "))
    (with-silent-modifications
      (unless (= (buffer-size) (length text))
        (erase-buffer)
        (insert text))
      (set-text-properties
       (point-min) (point-max)
       `(,@(when tos-run--image `(display ,tos-run--image))
         ,@(when-let* ((map (tos-run--keymap))) `(keymap ,map))
         ,@(when (> (car tos-run--margin) 0)
             `(line-prefix (space :width (,(car tos-run--margin))))))))
    (goto-char (point-min))
    (when cursor-type (setq cursor-type nil))     ; some modes set it now and then
    (when (and old (not (eq old tos-run--image)))
      (image-flush old t))))

(defun tos-run--filter (process data)
  "Take DATA from the TOS connection PROCESS; show the newest frame."
  (let ((buffer (process-get process 'tos-run-buffer)))
    (when (and (buffer-live-p buffer)
               (eq process (buffer-local-value 'tos-run--connection buffer)))
      (with-current-buffer buffer
        (let ((bytes (if (string-empty-p tos-run--pending) data
                       (concat tos-run--pending data)))
              (frame nil)
              (start 0))
          (while (when-let* ((nl (string-search "\n" bytes start))
                             (len (and (eq (aref bytes start) ?F)
                                       (string-to-number
                                        (substring bytes (+ start 2) nl))))
                             ((<= (+ nl 1 len) (length bytes))))
                   (setq frame (cons (1+ nl) (+ nl 1 len))
                         start (+ nl 1 len))))
          (when frame
            (setq tos-run--frame (substring bytes (car frame) (cdr frame))))
          (setq tos-run--pending (substring bytes start))
          (when frame (tos-run--show)))))))

(defun tos-run--resize (_frame)
  "Fit and center the image again when a screen's window changes size."
  (dolist (buffer (tos-run--buffers))
    (with-current-buffer buffer
      (when-let* ((room (tos-run--window-size)))
        (unless (equal tos-run--layout room)
          (tos-run--show)
          (when (eq tos-run-view 'fit) (tos-run--send-view)))))))

(defun tos-run--send-view ()
  "Tell TOS what to show: `tos-run-view'."
  (pcase tos-run-view
    ('nil (tos-run--send "v 0 0 640 480"))
    ('fit (when-let* ((room (tos-run--window-size)))
            (tos-run--send "f %d %d" (car room) (cdr room))))
    (`(,x ,y ,w ,h) (tos-run--send "v %d %d %d %d" x y w h))))

(defun tos-run-set-view (view)
  "Show another part of TempleOS's canvas in this screen.
VIEW is as in the variable `tos-run-view'.  Interactively, type it
as X,Y,W,H, or \"fit\", or nothing for TempleOS's screen."
  (interactive
   (list (let ((s (string-trim (read-string "View (X,Y,W,H, fit, or nothing for the screen): "))))
           (cond ((string-empty-p s) nil)
                 ((string= s "fit") 'fit)
                 ((string-match-p "\\`-?[0-9]+\\(?:[, ]+-?[0-9]+\\)\\{3\\}\\'" s)
                  (mapcar #'string-to-number (split-string s "[, ]+")))
                 (t (user-error "Not a view: %s" s))))))
  (setq-local tos-run-view view)
  (tos-run--send-view))

;;;; Keys

(defconst tos-run--function-keys
  '(escape return tab backspace delete insert home end prior next
    up down left right print scroll-lock pause menu
    f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12
    kp-0 kp-1 kp-2 kp-3 kp-4 kp-5 kp-6 kp-7 kp-8 kp-9 kp-decimal
    kp-home kp-left kp-up kp-right kp-down kp-prior kp-next kp-end kp-begin
    kp-insert kp-delete kp-enter kp-add kp-subtract kp-multiply kp-divide)
  "Function keys that TOS knows, by the names it knows them by.")

(defun tos-run--key-words (event)
  "Return what TOS calls the key of EVENT, \"NAME MODIFIERS\", or nil."
  (let* ((modifiers (event-modifiers event))
         (base (event-basic-type event))
         (name (pcase event
                 (27 "escape")          ; C-[
                 (127 "backspace")
                 ('backtab (push 'shift modifiers) "tab")
                 ('deletechar "delete")
                 (_ (cond ((eq base ?\s) "space")
                          ((and (integerp base) (< 32 base 127)) (string base))
                          ((memq base tos-run--function-keys)
                           (symbol-name base)))))))
    (when name
      (concat name " "
              (if (memq event '(27 127)) "-"
                (concat (and (memq 'control modifiers) "C")
                        (and (memq 'meta modifiers) "M")
                        (and (memq 'shift modifiers) "S")
                        (unless (seq-intersection modifiers '(control meta shift))
                          "-")))))))

(defun tos-run-input ()
  "Send the event that ran this command to TempleOS."
  (interactive)
  ;; As it was typed, before Emacs made RET of <return>.
  (let* ((keys (this-single-command-raw-keys))
         (event (aref keys (1- (length keys)))))
    (if (consp event)
        (tos-run--mouse event)
      (when-let* ((words (tos-run--key-words event)))
        (tos-run--send "h %s" words)))))

(defun tos-run-send-literal (event)
  "Send the next key EVENT to TempleOS, whatever Emacs binds it to."
  (interactive (list (let ((inhibit-quit t))
                       (prog1 (read-event "TempleOS key: ")
                         (setq quit-flag nil)))))
  (when-let* ((words (tos-run--key-words event)))
    (if (string-match-p "\\`. " words)
        (tos-run--send "c %d %s" (aref words 0) (substring words 2))
      (tos-run--send "n %s" words))))

(defun tos-run-send-control-c ()
  "Send Control-C to TempleOS, which copies there."
  (interactive)
  (tos-run--send "c %d C" ?c))

(defun tos-run-menu ()
  "Press the Windows key in TempleOS, which opens its pull-down menu."
  (interactive)
  (tos-run--send "n super -"))

;;;; Whose key is it?
;;
;; In the states where TempleOS comes first, the image has a `keymap'
;; text property.  Emacs looks there before it looks in the maps of
;; minor modes, and in those of modal editing packages.  A key that
;; Emacs may want is bound to a menu item with a filter, which gives way
;; when it does; Emacs then goes on to its other maps.

(defvar tos-run-mode-map)

(defvar tos-run--asking nil
  "Non-nil while finding out what a key does without TempleOS.")

(defun tos-run--spare-p (key)
  "Return non-nil if Emacs has no use for KEY, a vector, in a screen.
Nothing is bound to it, or only a command for editing text."
  (let* ((tos-run--asking t)
         (binding (key-binding key nil t)))
    (or (null binding) (numberp binding)
        (memq binding '(undefined ignore))
        (and (symbolp binding)
             (memq binding tos-run-passthrough-commands)
             (not (memq 'meta (event-modifiers (aref key 0))))))))

(defun tos-run--temple-p (key)
  "Return non-nil if TempleOS gets KEY in the state `temple'."
  (cond ((let ((tos-run--asking t))
           (or (lookup-key tos-run-mode-map key)
               (seq-some (lambda (k) (equal (key-parse k) key))
                         tos-run-emacs-keys)))
         nil)
        ((seq-some (lambda (k) (equal (key-parse k) key))
                   tos-run-passthrough-keys))
        ((or (memq (aref key 0) '(9 13 127))
             (null (seq-intersection (event-modifiers (aref key 0))
                                     '(control meta shift)))
             (characterp (aref key 0)))
         ;; A plain key.  C-i and C-m are the characters 9 and 13, which
         ;; in Emacs are TAB and RET, and no use here either.
         (or (not (characterp (aref key 0))) (<= 32 (aref key 0))
             (tos-run--spare-p key)))
        (t (tos-run--spare-p key))))

(defun tos-run--left-p (key)
  "Return non-nil if TempleOS gets KEY in the state `emacs'."
  (and (not (tos-run--commanding-p))
       (tos-run--spare-p key)))

(defun tos-run--give-way (key predicate)
  "Return a binding of KEY to `tos-run-input' while PREDICATE holds for KEY."
  `(menu-item "" tos-run-input
              :filter ,(lambda (command)
                         (and (not tos-run--asking)
                              (funcall predicate key)
                              command))))

(defun tos-run--bind-keys (map bases binding)
  "Bind in MAP the keys of BASES, with all modifiers that TempleOS knows.
BINDING is called with each key, a vector, and returns what to bind."
  (dolist (modifiers '(() (shift) (control) (meta) (control meta) (control shift)
                       (meta shift) (control meta shift)))
    (dolist (base bases)
      (unless (and (integerp base) modifiers
                   (or (<= ?A base ?Z)
                       (eq base ?\[)    ; C-[ is the prefix for Meta
                       (equal modifiers '(shift))
                       (and (memq 'shift modifiers) (not (<= ?a base ?z)))))
        (let ((key (vector (event-convert-list (append modifiers (list base))))))
          (define-key map key (funcall binding key))))))
  map)

(defun tos-run--bind-mouse (map)
  "Bind the mouse in MAP to `tos-run-input'."
  (dolist (n '(1 2 3 8 9))
    (dolist (kind '("down-mouse-" "mouse-" "drag-mouse-" "double-down-mouse-"
                    "double-mouse-" "double-drag-mouse-" "triple-down-mouse-"
                    "triple-mouse-" "triple-drag-mouse-"))
      (define-key map (vector (intern (format "%s%d" kind n)))
                  #'tos-run-input)))
  (dolist (k '(mouse-movement wheel-up wheel-down mouse-4 mouse-5
               double-wheel-up double-wheel-down triple-wheel-up triple-wheel-down))
    (define-key map (vector k) #'tos-run-input))
  map)

(defun tos-run--bind-commands (map)
  "Bind the commands of this package in MAP."
  (define-key map (kbd "C-c C-e") #'tos-run-keys-emacs)
  (define-key map (kbd "C-c C-j") #'tos-run-keys-temple)
  (define-key map (kbd "C-c C-k") #'tos-run-keys-all)
  (define-key map (kbd "C-c C-q") #'tos-run-send-literal)
  (define-key map (kbd "C-c C-c") #'tos-run-send-control-c)
  (define-key map (kbd "C-c C-w") #'tos-run-menu)
  (define-key map (kbd "C-c C-v") #'tos-run-set-view)
  map)

(defvar tos-run-mode-map
  (let ((map (make-sparse-keymap)))
    (define-key map [remap self-insert-command]
                `(menu-item "" tos-run-input
                            :filter ,(lambda (command)
                                       (and (not (tos-run--commanding-p))
                                            command))))
    ;; Those that Emacs turns into others, such as <return> into RET, are
    ;; bound as what they become: a mode may bind only that.
    (tos-run--bind-keys
     map (append (number-sequence 32 126) '(9 13 127 deletechar)
                 (seq-remove (lambda (key)
                               (or (memq key '(return tab backspace delete))
                                   (string-prefix-p "kp-" (symbol-name key))))
                             tos-run--function-keys))
     (lambda (key) (tos-run--give-way key #'tos-run--left-p)))
    (tos-run--bind-mouse map)
    (tos-run--bind-commands map))
  "Keymap of `tos-run-mode'.
What you bind here, Emacs keeps, except in the state where TempleOS
gets all keys.")

(defvar tos-run-temple-map
  (let ((map (make-sparse-keymap)))
    (tos-run--bind-keys map (append (number-sequence 32 126)
                                    '(backtab) tos-run--function-keys)
                        (lambda (key) (tos-run--give-way key #'tos-run--temple-p)))
    (tos-run--bind-mouse map)
    (tos-run--bind-commands map))
  "Keymap of the image while TempleOS gets plain keys.")

(defvar tos-run-all-map
  (let ((map (make-sparse-keymap)))
    (tos-run--bind-keys map (append (number-sequence 32 126)
                                    '(backtab) tos-run--function-keys)
                        (lambda (_key) #'tos-run-input))
    (tos-run--bind-mouse map)
    (define-key map (kbd "C-M-e") #'tos-run-keys-temple)
    map)
  "Keymap of the image while TempleOS gets all keys.")

(defvar tos-run-mouse-map
  (tos-run--bind-mouse (make-sparse-keymap))
  "Keymap of the image while Emacs gets the keys: only the mouse.")

(defun tos-run--keymap ()
  "Return the keymap that the image should have now, or nil."
  (when (tos-run--live-p)
    (pcase tos-run--keys
      ('temple tos-run-temple-map)
      ('all tos-run-all-map)
      (_ tos-run-mouse-map))))

;;;; The three states, and modal editing

(defvar evil-state)

(defvar tos-run-modal-packages
  `((evil-local-mode
     ,(lambda () (not (memq evil-state '(insert emacs))))
     evil-normal-state evil-insert-state)
    (god-local-mode
     ,(lambda () t) ignore ,(lambda () (god-local-mode -1)))
    (god-global-mode
     ignore ,(lambda () (god-local-mode 1)) ignore)
    (boon-local-mode
     ,(lambda () (bound-and-true-p boon-command-state))
     boon-set-command-state boon-set-special-state)
    (meow-mode
     ,(lambda () (not (bound-and-true-p meow-insert-mode)))
     ,(lambda () (meow--switch-state 'normal))
     ,(lambda () (meow--switch-state 'insert)))
    (xah-fly-keys
     ,(lambda () (not (bound-and-true-p xah-fly-insert-state-p)))
     xah-fly-command-mode-activate xah-fly-insert-mode-activate "xah-fly-"))
  "Modal editing packages that the states of a screen go along with.
Each element is a list (VARIABLE COMMANDING-P COMMAND INSERT PREFIX).
The package is in use in the current buffer if VARIABLE is non-nil.
Then COMMANDING-P returns non-nil if plain keys are commands; COMMAND
and INSERT are functions that go to the state where they are, and to
the one where they are not.  PREFIX is for a package with one state for
all buffers: the start of the names of its commands.")

(declare-function god-local-mode "ext:god-mode")
(declare-function meow--switch-state "ext:meow-util")

(defun tos-run--modal-package ()
  "Return the element of `tos-run-modal-packages' in use here, or nil."
  (seq-find (lambda (package)
              (and (boundp (car package)) (symbol-value (car package))))
            tos-run-modal-packages))

(defun tos-run--commanding-p ()
  "Return t if a modal editing package takes plain keys as commands."
  (when-let* ((package (tos-run--modal-package)))
    (and (funcall (nth 1 package)) t)))

(defvar tos-run--borrowed nil
  "The function that gives the state common to all buffers back, or nil.")

(defun tos-run--borrow ()
  "Have a modal package with one state for all buffers type in a screen.
When another buffer has the keyboard, it takes commands again."
  (with-current-buffer (window-buffer (selected-window))
    (if (and (derived-mode-p 'tos-run-mode) (tos-run--live-p)
             (not (eq tos-run--keys 'emacs)))
        (when-let* ((package (tos-run--modal-package))
                    ((nth 4 package))
                    ((tos-run--commanding-p)))
          (setq tos-run--borrowed (nth 2 package))
          (funcall (nth 3 package)))
      (when (and tos-run--borrowed (not (window-minibuffer-p)))
        (funcall (prog1 tos-run--borrowed
                   (setq tos-run--borrowed nil)))))))

(defun tos-run--set-keys (keys)
  "Go to the state KEYS: `temple', `emacs' or `all'."
  (unless (eq tos-run--keys keys)
    (setq tos-run--keys keys)
    (tos-run--show)
    ;; A key that is down now is not meant for TempleOS.
    (setcar tos-run--keyboard nil)
    (tos-run--update-keyboard)
    (force-mode-line-update)))

(defun tos-run--go (keys)
  "Go to the state KEYS, and take the modal editing package along."
  (when-let* ((package (tos-run--modal-package)))
    (when (xor (eq keys 'emacs) (tos-run--commanding-p))
      (funcall (nth (if (eq keys 'emacs) 2 3) package))
      (setq tos-run--borrowed nil)))
  (setq tos-run--commanding (tos-run--commanding-p))
  (tos-run--set-keys keys))

(defun tos-run-keys-emacs ()
  "Have all key bindings of Emacs work in this screen, modal ones too.
TempleOS gets only what is left.  In this state already, give the
plain keys back to TempleOS."
  (interactive)
  (if (eq tos-run--keys 'emacs)
      (tos-run-keys-temple)
    (tos-run--go 'emacs)
    (message "Emacs keys; %s goes back to TempleOS"
             (substitute-command-keys "\\[tos-run-keys-emacs]"))))

(defun tos-run-keys-temple ()
  "Send plain keys to TempleOS; Emacs keeps those with Control and Meta."
  (interactive)
  (tos-run--go 'temple)
  (message "TempleOS keys; %s for Emacs keys, %s for all"
           (substitute-command-keys "\\[tos-run-keys-emacs]")
           (substitute-command-keys "\\[tos-run-keys-all]")))

(defun tos-run-keys-all ()
  "Send all keys to TempleOS but C-M-e, which ends that."
  (interactive)
  (tos-run--go 'all)
  (message "All keys go to TempleOS; C-M-e ends that"))

(defun tos-run-keys-next (event)
  "Go to the next state of the screen whose mode line EVENT clicked on."
  (interactive "e")
  (with-selected-window (posn-window (event-start event))
    (pcase tos-run--keys
      ('temple (tos-run-keys-emacs))
      ('emacs (tos-run-keys-all))
      (_ (tos-run-keys-temple)))))

(defun tos-run--pre-command ()
  "Note whether plain keys are a modal package's, before a command."
  (setq tos-run--commanding (tos-run--commanding-p)))

(defun tos-run--post-command ()
  "Follow a command that changed the state of a modal package."
  (let ((commanding (tos-run--commanding-p))
        (prefix (nth 4 (tos-run--modal-package))))
    ;; This runs without the one above, too, when a command loop starts.
    (unless (memq tos-run--commanding (list commanding 'unknown))
      ;; A state of all buffers changes for others, too: Xah Fly Keys
      ;; takes commands after each use of the minibuffer.
      (if (or (null prefix)
              (and (symbolp this-command)
                   (string-prefix-p prefix (symbol-name this-command))))
          (tos-run--set-keys (if commanding 'emacs 'temple))
        (tos-run--borrow))))
  (setq tos-run--commanding 'unknown
        cursor-type nil))

(defvar tos-run--mode-line-map
  (let ((map (make-sparse-keymap)))
    (define-key map [mode-line mouse-1] #'tos-run-keys-next)
    map))

(defun tos-run--mode-line ()
  "Return what the mode line says after the name of the mode."
  (if (not (tos-run--live-p))
      (if (process-live-p tos-run--process) ":start" ":ended")
    (concat " "
            (propertize (pcase tos-run--keys
                          ('temple "[TempleOS keys]")
                          ('all "[all keys: C-M-e]")
                          (_ "[Emacs keys]"))
                        'help-echo "mouse-1: who gets the keys"
                        'mouse-face 'mode-line-highlight
                        'local-map tos-run--mode-line-map))))

;;;; Which screen has the keyboard

(defun tos-run--update-keyboard (&rest _)
  "Tell each TOS whether the keyboard is at its screen, if that changed."
  (let* ((window (selected-window))
         (frame (window-frame window))
         (display (and (eq (framep frame) 'x) (frame-parameter frame 'display))))
    (dolist (buffer (tos-run--buffers))
      (with-current-buffer buffer
        (let ((here (and (eq (window-buffer window) buffer)
                         (frame-focus-state frame)
                         t)))
          (when (tos-run--live-p)
            (when (and here display (not (equal display (cdr tos-run--keyboard))))
              (tos-run--send "x %s %s" display (or (getenv "XAUTHORITY") "-"))
              (setcdr tos-run--keyboard display))
            (unless (eq here (car tos-run--keyboard))
              (tos-run--send "k %d" (if here 1 0))
              (setcar tos-run--keyboard here))))))
    (tos-run--borrow)))

;;;; The mouse

(defun tos-run--button-bit (event)
  "Return the TOS bit of the mouse button of EVENT, or 0."
  (pcase (event-basic-type event)
    ('mouse-1 1) ('mouse-3 2) ('mouse-2 4) ('mouse-8 8) ('mouse-9 16) (_ 0)))

(defun tos-run--mouse-xy (event)
  "Return the pixel (X . Y) of the picture that the mouse EVENT is at, or nil."
  (let ((posn (event-end event)))
    (when (and (windowp (posn-window posn))
               (eq (window-buffer (posn-window posn)) (current-buffer))
               (not (posn-area posn)))
      ;; Window coordinates less the centering margin: this works on
      ;; the image, on its margin and below it alike.
      (when-let* ((xy (posn-x-y posn)))
        (cons (floor (- (car xy) (car tos-run--margin)) tos-run--scale)
              (floor (- (cdr xy) (cdr tos-run--margin))
                     tos-run--scale))))))

(defun tos-run--mouse (event)
  "Send the mouse EVENT to TOS."
  (let ((modifiers (event-modifiers event))
        (window (posn-window (event-start event))))
    ;; A click in a screen that is not selected also selects it.
    (when (and (memq 'down modifiers) (window-live-p window)
               (not (eq window (selected-window))))
      (select-window window))
    (when (derived-mode-p 'tos-run-mode)
      (pcase (event-basic-type event)
        ((or 'wheel-up 'mouse-4) (tos-run--send "w -1"))
        ((or 'wheel-down 'mouse-5) (tos-run--send "w 1"))
        (_
         (let ((bit (tos-run--button-bit event)))
           (setq tos-run--buttons
                 (if (memq 'down modifiers)
                     (logior tos-run--buttons bit)
                   (logand tos-run--buttons (lognot bit)))
                 ;; A button can come up outside of the screen.
                 tos-run--mouse-at (or (tos-run--mouse-xy event)
                                       tos-run--mouse-at))
           (tos-run--send "m %d %d %d" (car tos-run--mouse-at)
                          (cdr tos-run--mouse-at) tos-run--buttons)))))))

;;;; The mouse pointer

(defvar tos-run--saved-hourglass 'unset
  "`x-hourglass-pointer-shape' before a screen hid the pointer.")

(defvar x-hourglass-pointer-shape)
(defvar x-pointer-invisible)

(defun tos-run--refresh-pointers ()
  "Make every graphic frame build its pointers again."
  (dolist (frame (frame-list))
    (when (and (memq (framep frame) '(x w32 ns pgtk haiku))
               (frame-parameter frame 'mouse-color))
      (modify-frame-parameters
       frame `((mouse-color . ,(frame-parameter frame 'mouse-color)))))))

(defun tos-run--pointer (hide)
  "HIDE the pointer over screens, or show it again if HIDE is nil."
  (when (and (boundp 'x-pointer-invisible) (boundp 'x-hourglass-pointer-shape))
    (cond ((and hide (eq tos-run--saved-hourglass 'unset))
           (setq tos-run--saved-hourglass x-hourglass-pointer-shape
                 x-hourglass-pointer-shape x-pointer-invisible)
           (tos-run--refresh-pointers))
          ((and (not hide) (not (eq tos-run--saved-hourglass 'unset)))
           (setq x-hourglass-pointer-shape tos-run--saved-hourglass
                 tos-run--saved-hourglass 'unset)
           (tos-run--refresh-pointers)))))

;;;; The buffer and the processes

(define-derived-mode tos-run-mode nil "TOS"
  "The TempleOS screen of TOS.  Keys and the mouse go to TempleOS.
\\<tos-run-mode-map>
There are three states.  At the start, TempleOS gets the keys without
Control and Meta, and Emacs keeps those with them that it has a use for.
\\[tos-run-keys-emacs] is for Emacs keys: all key bindings work, also those of modal
editing packages; it goes back, too.  \\[tos-run-keys-all] is for all keys: TempleOS
gets every key but \\<tos-run-all-map>\\[tos-run-keys-temple], which goes back.
\\<tos-run-mode-map>
\\[tos-run-send-literal] sends the next key to TempleOS, whatever it is.

\\{tos-run-mode-map}"
  :interactive nil                      ; it erases the buffer
  (setq buffer-read-only t
        cursor-type nil
        truncate-lines t
        left-fringe-width 0
        right-fringe-width 0)
  (buffer-disable-undo)                 ; it would keep all the frames
  (setq-local track-mouse t
              mouse-fine-grained-tracking t
              show-trailing-whitespace nil
              display-line-numbers nil
              global-hl-line-mode nil
              line-spacing nil
              mode-line-process '(:eval (tos-run--mode-line)))
  (dolist (state '(default normal insert visual replace operator motion emacs))
    (set (make-local-variable
          (intern (format (if (eq state 'default) "evil-%s-cursor"
                            "evil-%s-state-cursor")
                          state)))
         '(nil)))                       ; no cursor
  (when tos-run-hide-pointer (tos-run--pointer t))
  (add-hook 'kill-emacs-hook #'tos-run--exit)
  (add-hook 'window-size-change-functions #'tos-run--resize)
  (add-hook 'window-buffer-change-functions #'tos-run--update-keyboard)
  (add-hook 'window-selection-change-functions #'tos-run--update-keyboard)
  (add-function :after after-focus-change-function #'tos-run--update-keyboard)
  (add-hook 'pre-command-hook #'tos-run--pre-command nil t)
  (add-hook 'post-command-hook #'tos-run--post-command 90 t)
  (add-hook 'kill-buffer-hook #'tos-run--cleanup nil t)
  (add-hook 'change-major-mode-hook #'tos-run--cleanup nil t)
  (tos-run--show))

;; Other packages leave the keys of such buffers alone.
(put 'tos-run-mode 'mode-class 'special)

(declare-function evil-set-initial-state "ext:evil-core")
(declare-function evil-set-command-property "ext:evil-common")
(with-eval-after-load 'evil
  (evil-set-initial-state 'tos-run-mode 'insert)
  ;; Evil records what is typed, to do it again.
  (evil-set-command-property 'tos-run-input :repeat 'ignore))

;; The socket stays for as long as TOS runs: TOS connects again after
;; TempleOS's Reboot().
(defun tos-run--hang-up ()
  "Listen no longer for a TOS, and remove the socket."
  (when (process-live-p tos-run--server)
    (delete-process tos-run--server))
  (when tos-run--folder
    (ignore-errors (delete-directory tos-run--folder t))
    (setq tos-run--folder nil)))

(defun tos-run--exit ()
  "Leave no sockets behind when Emacs ends: it kills no buffers then."
  (dolist (buffer (tos-run--buffers))
    (with-current-buffer buffer (tos-run--hang-up))))

(defun tos-run--cleanup ()
  "Let go of TOS, or stop it if it was started for the current buffer."
  (unless tos-run--attached
    (tos-run--send "q")
    (when (process-live-p tos-run--process)
      (let ((process tos-run--process))
        (run-at-time 2 nil (lambda ()
                             (when (process-live-p process)
                               (kill-process process)))))))
  (when (process-live-p tos-run--connection)
    (delete-process tos-run--connection))
  (tos-run--hang-up)
  (when tos-run--borrowed
    (funcall (prog1 tos-run--borrowed (setq tos-run--borrowed nil))))
  (unless (remq (current-buffer) (tos-run--buffers))
    (tos-run--pointer nil)
    (remove-hook 'kill-emacs-hook #'tos-run--exit)
    (remove-hook 'window-size-change-functions #'tos-run--resize)
    (remove-hook 'window-buffer-change-functions #'tos-run--update-keyboard)
    (remove-hook 'window-selection-change-functions #'tos-run--update-keyboard)
    (remove-function after-focus-change-function #'tos-run--update-keyboard)))

(defun tos-run--connected (process event)
  "Take note that TOS connected or went away: PROCESS had EVENT."
  (let ((buffer (process-get process 'tos-run-buffer)))
    (when (buffer-live-p buffer)
      (with-current-buffer buffer
        (cond
         ((string-prefix-p "open" event)
          (when (process-live-p tos-run--connection)
            (delete-process tos-run--connection))
          (setq tos-run--connection process
                tos-run--since (float-time)
                tos-run--pending ""
                tos-run--buttons 0
                tos-run--keyboard (list nil))
          (when tos-run-view (tos-run--send-view))
          (tos-run--update-keyboard)
          (when (eq (window-buffer) buffer)
            (message "TempleOS keys; %s for Emacs keys, %s for all"
                     (substitute-command-keys "\\[tos-run-keys-emacs]")
                     (substitute-command-keys "\\[tos-run-keys-all]"))))
         ((and (eq process tos-run--connection) (not (process-live-p process)))
          (tos-run--show)               ; without its keymap
          (tos-run--disconnected)))
        (force-mode-line-update)))))

(defun tos-run--disconnected ()
  "Go on after TOS has closed the connection to the current buffer."
  (cond ((process-live-p tos-run--process))     ; it tells the rest, or connects again
        ((and (eq tos-run--attached 'send)
              (> (- (float-time) tos-run--since) 2))
         ;; Did it end, or is it back in a moment, after a Reboot()?
         (run-at-time 1 nil (lambda (buffer)
                              (when (buffer-live-p buffer)
                                (with-current-buffer buffer
                                  (unless (or (tos-run--live-p)
                                              (process-live-p tos-run--process))
                                    (tos-run--launch)))))
                      (current-buffer)))
        (t (message "The TempleOS screen %s closed" (buffer-name)))))

(defun tos-run--launch ()
  "Run the command that has a TOS connect to the current buffer."
  (let ((buffer (current-buffer))
        (log (get-buffer-create (format "%s log" (buffer-name)))))
    (with-current-buffer log (erase-buffer))
    (setq tos-run--process
          (make-process
           :name "tos-run"
           :buffer log
           :connection-type 'pipe
           :noquery t
           :command tos-run--command
           :sentinel
           (lambda (process event)
             (unless (or (process-live-p process)
                         (and (zerop (process-exit-status process))
                              (buffer-live-p buffer)
                              (buffer-local-value 'tos-run--attached buffer)))
               (message "TempleOS ended: %s"
                        (tos-run--last-words log (string-trim event)))
               (when (buffer-live-p buffer)
                 (with-current-buffer buffer
                   (tos-run--hang-up)          ; none will come now
                   (force-mode-line-update)))))))))

(defun tos-run--open (command name attached)
  "Run COMMAND, a list, to have a TOS show its screen in a new buffer.
The symbol `socket' in COMMAND is where the option --emacs-socket goes;
without it, that goes to the end.  NAME is the buffer's name.  ATTACHED
is what `tos-run--attached' is to be.  Return the buffer."
  (unless (image-type-available-p 'png)
    (user-error "This Emacs can't show PNG images"))
  (let* ((buffer (generate-new-buffer name))
         (folder (make-temp-file "tos-run-" t))   ; nobody else can look into it
         (socket (expand-file-name "socket" folder))
         (option (list "--emacs-socket" socket)))
    (condition-case err
        (with-current-buffer buffer
          (tos-run-mode)
          (setq tos-run--folder folder
                tos-run--attached attached
                tos-run--command
                (if-let* ((rest (memq 'socket command)))
                    (append (take (- (length command) (length rest)) command)
                            option (cdr rest))
                  (append command option))
                tos-run--server
                (make-network-process
                 :name "tos-run-server"
                 :server t
                 :family 'local
                 :service socket
                 :coding 'binary
                 :noquery t
                 :filter #'tos-run--filter
                 :sentinel #'tos-run--connected
                 :plist (list 'tos-run-buffer buffer)))
          (tos-run--launch))
      (error                            ; no such program
       (kill-buffer buffer)
       (signal (car err) (cdr err))))
    (pop-to-buffer-same-window buffer)
    buffer))

(defun tos-run--last-words (log event)
  "Return EVENT, with the last line of the buffer LOG if there is one."
  (let ((line (and (buffer-live-p log)
                   (with-current-buffer log
                     (goto-char (point-max))
                     (skip-chars-backward " \n")
                     (buffer-substring (line-beginning-position) (point))))))
    (if (and line (string-prefix-p "tos:" line)) (concat event ": " line) event)))

(defconst tos-run--directory
  (file-name-directory (file-truename (or load-file-name buffer-file-name
                                          default-directory)))
  "The folder that this file is in.")

(defun tos-run--program ()
  "Return the TOS program."
  (let ((built (expand-file-name "../tos" tos-run--directory)))
    (cond (tos-run-program
           (or (executable-find tos-run-program)
               (user-error "`tos-run-program' names no program: %s"
                           tos-run-program)))
          ((and (file-regular-p built) (file-executable-p built)) built)
          ((executable-find "tos"))
          (t (user-error "Set `tos-run-program' to the TOS program first")))))

(defun tos-run--expand (arguments)
  "Return ARGUMENTS, with the home folder in those that begin with \"~/\"."
  (mapcar (lambda (argument)
            (if (string-prefix-p "~/" argument)
                (expand-file-name argument)
              argument))
          arguments))

;;;###autoload
(defun tos-run-start (command &optional name)
  "Run COMMAND, a TOS program and its arguments, in a buffer.
COMMAND is a list of strings, such as (\"tos\" \"run\" \"Game.HC\").
The option --emacs-socket and its socket go to the end, or to where the
symbol `socket' is in the list.  NAME is the name of the buffer, *tos-run*
by default.  Return the buffer.  When it is killed, TOS ends, but for one
of \"tos start\"."
  (tos-run--open command (or name "*tos-run*")
                 (and (equal (nth 1 command) "start") 'start)))

;;;###autoload
(defun tos-run (&optional arguments)
  "Start the TempleOS desktop of TOS in a buffer.
With a prefix argument, read ARGUMENTS first: more options of \"tos
run\", and maybe the files of a program to run in place of the desktop.
The options in `tos-run-arguments' come before them.  The program is
`tos-run-program'."
  (interactive
   (list (and current-prefix-arg
              (split-string-and-unquote
               (read-string "Options of tos run: ")))))
  (tos-run-start (append (list (tos-run--program) "run" 'socket)
                         (tos-run--expand tos-run-arguments)
                         (tos-run--expand arguments))))

(defun tos-run--instances ()
  "Return the TOS instances that run, a list of (ID . DESCRIPTION)."
  (mapcar (lambda (line)
            (let ((words (split-string line)))      ; ID PID UP SCREEN RUNS
              (cons (car words) (string-join (nthcdr 2 words) "  "))))
          (cdr (process-lines (tos-run--program) "list"))))

;;;###autoload
(defun tos-run-attach (id)
  "Show the screen of the running TOS instance ID in a buffer.
It goes on without the buffer.  TOS makes the IDs, or its --id option;
\"tos start\" starts an instance without a screen."
  (interactive
   (let* ((instances (or (tos-run--instances)
                         (user-error "No TOS runs; M-x tos-run starts one")))
          (completion-extra-properties
           (list :annotation-function
                 (lambda (id) (concat "  " (cdr (assoc id instances)))))))
     (list (if (cdr instances)
               (completing-read "TOS instance: " instances nil t)
             (caar instances)))))
  (tos-run--open (list (tos-run--program) "send" id)
                 (format "*tos-run %s*" id) 'send))

(provide 'tos-run)
;;; tos-run.el ends here
