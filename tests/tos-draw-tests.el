;;; tos-draw-tests.el --- Tests of lisp/tos-draw.el  -*- lexical-binding: t; -*-

;; emacs -Q --batch -l lisp/tos-draw.el -l tests/tos-draw-tests.el \
;;       -f ert-run-tests-batch-and-exit
;;
;; They need the program ./tos.  Emacs shows no pictures here, so some tests
;; tell the library that it does.

;;; Code:

(require 'ert)
(require 'ert-x)
(require 'cl-lib)
(require 'dired)
(require 'loaddefs-gen)
(require 'tos-draw)

(defconst tos-draw-tests--library
  (expand-file-name "../lisp/tos-draw.el" (file-name-directory (or load-file-name buffer-file-name)))
  "The library.")

;;;; Data

(defun tos-draw-tests--ints (size &rest numbers)
  "Return NUMBERS as bytes, SIZE for each."
  (mapconcat (lambda (n) (apply #'unibyte-string
                                (cl-loop for i below size collect (logand 255 (ash n (* -8 i))))))
             numbers ""))

(defconst tos-draw-tests--line
  (concat "\1\4\12" (tos-draw-tests--ints 4 0 0 7 3) "\0")
  "A sprite: a red line, 8 pixels wide and 4 high.")

(defconst tos-draw-tests--mesh
  (concat "\30" (tos-draw-tests--ints 4 3 1 0 0 0 8 0 0 0 8 0 4 0 1 2) "\0")
  "A sprite: a mesh with one triangle, which spins.")

(defconst tos-draw-tests--gr
  (concat (tos-draw-tests--ints 8 0) (tos-draw-tests--ints 4 0 0 3 8 2 0)
          "\1\2\3\0\0\0\0\0\4\5\377\0\0\0\0\0")
  "A .GR file, 3 pixels wide and 2 high.")

(defun tos-draw-tests--document (text &rest bins)
  "Return a file with TEXT and BINS, which have the numbers from 1 on."
  (concat (encode-coding-string text 'cp437-unix) "\0"
          (cl-loop for bin in bins for num from 1
                   concat (concat (tos-draw-tests--ints 4 num 0 (length bin) 1) bin))))

(defun tos-draw-tests--packed (bytes)
  "Return BYTES as a .Z file of TempleOS has them, though no shorter."
  (concat (tos-draw-tests--ints 8 (+ 17 (length bytes)) (length bytes)) "\1" bytes))

;;;; Helpers

(defmacro tos-draw-tests--with (files &rest body)
  "Do BODY in a folder with FILES, a list of (NAME . BYTES)."
  (declare (indent 1) (debug t))
  `(tos-draw-tests--call ,files (lambda () ,@body)))

(defun tos-draw-tests--call (files function)
  "Call FUNCTION in a folder with FILES; see `tos-draw-tests--with'."
  (let* ((top (file-truename (make-temp-file "tos-tests-" t)))
         (default-directory (file-name-as-directory top))
         (before (buffer-list))
         (inhibit-message t)
         (vc-handled-backends nil)
         (tos-draw-program nil) (tos-draw-scale 2) (tos-draw-background 'transparent)
         (tos-draw-animate t)
         (tos-draw--animated nil) (tos-draw--timer nil))
    (tos-draw-clear-cache)
    (dolist (file files) (tos-draw-tests--put (car file) (cdr file)))
    (unwind-protect (save-window-excursion (funcall function))
      (when (timerp tos-draw--timer) (cancel-timer tos-draw--timer))
      (dolist (buffer (buffer-list))
        (unless (memq buffer before)
          (with-current-buffer buffer (set-buffer-modified-p nil))
          (kill-buffer buffer)))
      (delete-directory top t))))

(defun tos-draw-tests--put (file bytes)
  "Write BYTES to FILE, and nothing else."
  (make-directory (or (file-name-directory (expand-file-name file)) ".") t)
  (let ((coding-system-for-write 'no-conversion)
        (file-name-handler-alist nil))
    (write-region bytes nil file nil 'silent)))

(defun tos-draw-tests--get (file)
  "Return the bytes in FILE."
  (with-temp-buffer
    (set-buffer-multibyte nil)
    (insert-file-contents-literally file)
    (buffer-string)))

(defmacro tos-draw-tests--runs (&rest body)
  "Do BODY and return how often the program was run."
  (declare (debug t))
  `(let ((runs 0))
     (cl-letf* ((run (symbol-function 'tos-draw--call))
                ((symbol-function 'tos-draw--call)
                 (lambda (&rest arguments) (cl-incf runs) (apply run arguments))))
       ,@body)
     runs))

(defmacro tos-draw-tests--as-if-displayed (&rest body)
  "Do BODY as if this Emacs could show pictures."
  (declare (debug t))
  `(cl-letf (((symbol-function 'tos-draw-displayable-p) #'always)) ,@body))

(defun tos-draw-tests--pick (result &rest properties)
  "Return the PROPERTIES of RESULT."
  (mapcar (lambda (property) (plist-get result property)) properties))

;;;; Drawing

(ert-deftest tos-draw-test-options ()
  "The options that the settings stand for."
  (let ((tos-draw-animate t))
    (cl-flet ((options (scale background)
                (let ((tos-draw-scale scale) (tos-draw-background background)) (tos-draw-options))))
      (should (equal (options 3 'transparent) '("--scale" "3")))
      (should (equal (options nil 4) '("--scale" "1" "--bg" "4")))
      (should (equal (options 1 'paper) '("--scale" "1" "--bg" "15")))
      (should (equal (let ((tos-draw-scale 3) (tos-draw-background 'paper)) (tos-draw-options 7))
                     '("--scale" "7" "--bg" "15")))
      (cl-letf (((symbol-function 'frame-parameter) (lambda (&rest _) 'dark)))
        (should (equal (options 1 'auto) '("--scale" "1" "--bg" "15"))))
      (cl-letf (((symbol-function 'frame-parameter) (lambda (&rest _) 'light)))
        (should (equal (options 1 'auto) '("--scale" "1"))))
      (let ((tos-draw-animate nil))
        (should (equal (options 1 'transparent) '("--scale" "1" "--format" "png")))))
    ;; As high as the text.
    (cl-letf (((symbol-function 'display-graphic-p) #'always)
              ((symbol-function 'frame-char-height) (lambda (&rest _) 23)))
      (let ((tos-draw-scale nil)) (should (= (tos-draw--default-scale) 3))))))

(ert-deftest tos-draw-test-words ()
  "Words of a request: code page 437, and %XX for what isn't plain."
  (should (equal (mapcar #'tos-draw--word '("--scale" "a b%c" "é\n█" "\377" ""))
                 '("--scale" "a%20b%25c" "%82%0A%DB" "%FF" "%00"))))

(ert-deftest tos-draw-test-render ()
  "Many pictures in one run; what was drawn is remembered."
  (tos-draw-tests--with nil
    (let* ((requests `(("sprite" ,tos-draw-tests--line) ("sprite" "\0")
                       ("gr" ,tos-draw-tests--gr "--scale" "3") ("sprite" ,tos-draw-tests--line "--sclae" "2")
                       ("sprite" ,tos-draw-tests--mesh "--frames" "9") ("sprite" ,tos-draw-tests--line)
                       ("sprite" ,tos-draw-tests--line "--label" "a é%")))
           results)
      (should (= (tos-draw-tests--runs (setq results (tos-draw-render requests))) 1))
      (should (equal (mapcar (lambda (result) (tos-draw-tests--pick result :type :width :height :frames)) results)
                     '((png 8 4 1) (nil nil nil nil) (png 9 6 nil) (nil nil nil nil) (gif 16 17 9) (png 8 4 1) (png 40 8 1))))
      (should (equal (plist-get (nth 1 results) :error) "there is nothing to draw"))
      (should (string-search "--sclae" (plist-get (nth 3 results) :error)))
      (dolist (result results)
        (unless (plist-get result :error)
          (should-not (multibyte-string-p (plist-get result :data)))
          (should (string-prefix-p (if (eq (plist-get result :type) 'gif) "GIF89a" "\211PNG\r\n")
                                   (plist-get result :data)))
          (should (= (length (plist-get result :data)) (plist-get result :bytes)))))
      ;; Again, and only what is new needs the program.
      (should (= (tos-draw-tests--runs (should (equal (tos-draw-render requests) results))) 0))
      (should (equal (tos-draw-render-one "sprite" "\0") '(:error "there is nothing to draw")))
      (should (equal (seq-take (tos-draw-render-one "sprite" tos-draw-tests--line) 6) '(:type png :width 8 :height 4)))
      (should (= (tos-draw-tests--runs (tos-draw-render (cons '("sprite" "\1\1\0") requests))) 1))
      (should (= (tos-draw-tests--runs (tos-draw-render-one "sprite" tos-draw-tests--line "--scale" "2")) 1))
      (tos-draw-clear-cache)
      ;; What is there twice is drawn once.
      (let ((draw (symbol-function 'tos-draw--run)) asked)
        (cl-letf (((symbol-function 'tos-draw--run)
                   (lambda (requests) (push (length requests) asked) (funcall draw requests))))
          (should (equal (tos-draw-render requests) results)))
        (should (equal asked '(6))))
      (should (= (tos-draw-tests--runs (should-not (tos-draw-render nil))) 0))
      ;; There is an end to what it remembers.
      (cl-letf ((tos-draw--cache-limit 100))
        (tos-draw-render-one "sprite" tos-draw-tests--line "--scale" "5")
        (should (= (hash-table-count tos-draw--cache) 1))))))

(ert-deftest tos-draw-test-failures ()
  "A program that isn't there, or isn't TOS: an error for each picture, now only."
  (tos-draw-tests--with '(("no-tos" . "#!/bin/sh\necho 'tos: no command or file extract' >&2\nexit 2\n")
                          ("half-tos" . "#!/bin/sh\nprintf '(:index 0 :type png :bytes 2)\\nab(:index 1 :type png :bytes 9)\\nab'\nexit 3\n"))
    (set-file-modes "no-tos" #o700)
    (set-file-modes "half-tos" #o700)
    (let ((requests `(("sprite" ,tos-draw-tests--line) ("sprite" ,tos-draw-tests--mesh))))
      (let ((tos-draw-program "/no/such/tos"))
        (dolist (result (tos-draw-render requests))
          (should (string-suffix-p " names no program: /no/such/tos" (plist-get result :error)))))
      (let ((tos-draw-program (expand-file-name "no-tos")))
        (should (equal (mapcar (lambda (result) (plist-get result :error)) (tos-draw-render requests))
                       (make-list 2 "no command or file extract"))))
      ;; What went wrong is tried again, and what was drawn isn't.
      (let ((tos-draw-program (expand-file-name "half-tos")))
        (should (equal (mapcar (lambda (result) (tos-draw-tests--pick result :data :error)) (tos-draw-render requests))
                       '(("ab" nil) (nil "The program ended with status 3"))))
        (should (= (tos-draw-tests--runs (tos-draw-render requests)) 1))
        (should (= (tos-draw-tests--runs (tos-draw-render-one "sprite" tos-draw-tests--line)) 0)))
      ;; Another program draws all again.
      (should (equal (mapcar (lambda (result) (tos-draw-tests--pick result :width :error)) (tos-draw-render requests))
                     '((8 nil) (17 nil))))
      ;; The current folder isn't used.
      (let ((default-directory "/no/such/folder/"))
        (should (plist-get (tos-draw-render-one "sprite" tos-draw-tests--line "--scale" "3") :data))))))

;;;; Files and bins

(ert-deftest tos-draw-test-bins ()
  "The bins of a file, of a compressed one, and of a buffer."
  (let* ((document (tos-draw-tests--document "Á $SP,\"<1>\",BI=1$" tos-draw-tests--line "\377\0\200" ""))
         (bins `((1 . ,tos-draw-tests--line) (2 . "\377\0\200") (3 . ""))))
    (tos-draw-tests--with `(("A.DD" . ,document) ("B.DD.Z" . ,(tos-draw-tests--packed document))
                            ("None.HC" . "I64 i;\n") ("Bad.DD.Z" . ,(concat (tos-draw-tests--ints 8 20 99) "\2abc")))
      (should (equal (tos-draw-file-bins "A.DD") bins))
      (should (equal (tos-draw-file-bins "B.DD.Z") bins))
      (should (equal (tos-draw-file-bytes "B.DD.Z") document))
      (should-not (tos-draw-file-bins "None.HC"))
      (should (string-search "damaged" (cadr (should-error (tos-draw-file-bins "Bad.DD.Z")))))
      (should-error (tos-draw-file-bins "Nix"))
      ;; Cut off: what is there.
      (should (equal (tos-draw-bins (substring document 0 (- (length document) 17)))
                     `((1 . ,tos-draw-tests--line) (2 . "\377\0"))))
      (with-current-buffer (find-file-noselect "A.DD")
        (should (equal (tos-draw-buffer-bins) bins))
        (narrow-to-region 1 2)
        (should (equal (tos-draw-buffer-bins) bins)))
      (dolist (coding '(cp437-unix latin-1-unix no-conversion))
        (with-current-buffer (let ((coding-system-for-read coding)) (find-file-noselect "A.DD"))
          (should (equal (tos-draw-buffer-bins) bins))
          (kill-buffer)))
      (with-current-buffer (find-file-literally "A.DD")
        (should (equal (tos-draw-buffer-bins) bins))))))

(ert-deftest tos-draw-test-pointers ()
  "The bins of other files: BP=\"FILE,NUM\" and BP=\"FILE,TAG\"."
  (let ((document (tos-draw-tests--document "$SP,\"One\",BI=1$ $IB+X,A=\"Two é\",BI=2$ $BT,\"No\"$ $SP,\"\",BI=3$" "a" "b" "c")))
    (tos-draw-tests--with `(("Src/A.DD.Z" . ,(tos-draw-tests--packed document)) ("Src/B.HC" . ,document)
                            ("T/Kernel/KernelA.HH" . "") ("T/Demo/C.HC.Z" . ,document) ("T/Home/D.HC" . ,document)
                            ("T/Src/E.HC" . ,document))
      (cl-flet ((get (pointer) (tos-draw-bin-pointer pointer (expand-file-name "Src/"))))
        (should (equal (mapcar #'get '("A.DD.Z,1" "A.DD,2" "B.HC.Z,3" "../Src/B.HC,1" "A.DD,One" "A.DD,Two é"))
                       '("a" "b" "c" "a" "a" "b")))
        (should-not (delq nil (mapcar #'get '("A.DD,4" "A.DD,Three" "A.DD,one" "A.DD" "Nix,1" "D:/Src/A.DD,1" "A.DD," ",1"))))
        ;; What is on C: is in the TempleOS that comes with TOS.
        (should (= (length (get "::/Demo/Graphics/SpritePut.HC,2")) 12546))
        (should (= (length (get "C:/PersonalMenu.DD.Z,3")) 1514)))
      (cl-flet ((get (pointer) (tos-draw-bin-pointer pointer (expand-file-name "T/Src/"))))
        (should (equal (mapcar #'get '("E.HC,1" "::/Demo/C.HC,2" "/Demo/C.HC,3" "~/D.HC,1" "c:/Src/E.HC.Z,2"))
                       '("a" "b" "c" "a" "b")))
        ;; What isn't in this one may be there.
        (should (get "::/Demo/Graphics/SpritePut.HC,2")))
      ;; A file that has changed is read again.
      (let ((default-directory (expand-file-name "Src/")))
        (should (equal (tos-draw-bin-pointer "B.HC,1") "a"))
        (tos-draw-tests--put "B.HC" (tos-draw-tests--document "" "new"))
        (set-file-times "B.HC" (time-add nil 10))
        (should (equal (tos-draw-bin-pointer "B.HC,1") "new"))))))

;;;; Showing

(ert-deftest tos-draw-test-view ()
  "One sprite: what it is made of, zoom, and writing it."
  (tos-draw-tests--with nil
    (tos-draw-view tos-draw-tests--line "Line")
    (should (derived-mode-p 'tos-draw-view-mode))
    (should buffer-read-only)
    (should (equal (buffer-string) "Line

[a picture of 8×4 pixels; only a graphical frame can show it]

8×4 pixels, each drawn 4×4
The origin is 0 from the left and 0 from the top
20 bytes, 2 elements: color, line

+ and - zoom, w writes it to a file, q quits.\n"))
    (dolist (key '(("+" . 5) ("=" . 6) ("-" . 5)))
      (call-interactively (key-binding (car key)))
      (should (string-search (format "each drawn %d×%d" (cdr key) (cdr key)) (buffer-string))))
    (tos-draw-zoom-out 99)
    (should (= tos-draw--scale 1))
    (tos-draw-zoom-in 99)
    (should (= tos-draw--scale 64))
    (setq tos-draw--scale 2)
    (dolist (file '("a.png" "b.GIF"))
      (tos-draw-write file)
      (should (equal (plist-get (tos-draw-render-one "sprite" tos-draw-tests--line "--scale" "2" "--format"
                                                     (downcase (file-name-extension file)))
                                :data)
                     (tos-draw-tests--get file))))
    (should-error (tos-draw-write "c.txt") :type 'user-error)
    ;; A mesh, and one without an end.
    (tos-draw-view (substring tos-draw-tests--mesh 0 -1))
    (should (string-prefix-p "A sprite\n" (buffer-string)))
    (should (string-search "Its mesh has 3 vertices and 1 triangles\nIt has no end: the data is damaged\n" (buffer-string)))
    (cl-letf (((symbol-function 'read-file-name) (lambda (&rest arguments) (nth 4 arguments))))
      (call-interactively (key-binding "w")))
    (should (string-prefix-p "GIF89a" (tos-draw-tests--get "A-sprite.gif")))
    (tos-draw-view "\0" "Empty")
    (should (string-search "It can't be drawn: there is nothing to draw" (buffer-string)))
    (should-error (tos-draw-write "d.png") :type 'user-error)
    (tos-draw-tests--as-if-displayed
     (tos-draw-view tos-draw-tests--line)
     (goto-char (point-min))
     (let ((image (get-text-property (prop-match-beginning (text-property-search-forward 'display)) 'display)))
       (should (equal (list (car image) (image-property image :type) (image-property image :scale)) '(image png 1)))))))

(ert-deftest tos-draw-test-view-at-point ()
  "The sprite of the command at point, or one that is asked for."
  (tos-draw-tests--with `(("A.HC" . ,(tos-draw-tests--document "One $SP,\"<1>\",BI=1$ two $SP,\"<2>\",BI=2$\n$SP,\"3\",BI=9,BP=\"B.HC,1\"$\n"
                                                              tos-draw-tests--line tos-draw-tests--mesh))
                          ("B.HC" . ,(tos-draw-tests--document "" "\1\1\0")) ("C.HC" . "I64 i;\n"))
    (with-current-buffer (find-file-noselect "A.HC")
      (cl-letf (((symbol-function 'completing-read) (lambda (_prompt choices &rest _) (car (last choices)))))
        (cl-flet ((view (text)
                    (with-current-buffer "A.HC"
                      (goto-char (point-min))
                      (search-forward text)
                      (backward-char)
                      (save-window-excursion
                        (call-interactively #'tos-draw-view)
                        (buffer-substring (point-min) (pos-eol))))))
          (should (equal (view "<1>") "A.HC, bin 1"))
          (should (equal (view "<2>") "A.HC, bin 2"))
          (should (equal (view "\"3\"") "B.HC,1"))
          (should (equal (view "One ") "A.HC, bin 2")))))
    (with-current-buffer (find-file-noselect "C.HC")
      (should-error (call-interactively #'tos-draw-view) :type 'user-error))))

(ert-deftest tos-draw-test-file ()
  "All sprites of a file: a list, and one of it."
  (let ((document (tos-draw-tests--document "$SP,\"<1>\",BI=1$ $SP,\"Top\",BI=2$ $SP,\"\",BI=3$" tos-draw-tests--line tos-draw-tests--mesh "\0")))
    (tos-draw-tests--with `(("A.DD.Z" . ,(tos-draw-tests--packed document)) ("None.HC" . "I64 i;\n"))
      (should (= (tos-draw-tests--runs (tos-draw-file "A.DD.Z")) 2)) ; to expand it, and to draw
      (should (derived-mode-p 'tos-draw-file-mode))
      (should (looking-at ".*/A\\.DD\\.Z: 3 bins$"))
      (should (equal (buffer-substring (pos-eol) (point-max)) "

Bin 1  20 bytes  8×4 pixels  color, line
[a picture of 8×4 pixels; only a graphical frame can show it]

Bin 2 \"Top\"  62 bytes  17×17 pixels  mesh
[a picture of 17×17 pixels; only a graphical frame can show it]

Bin 3  1 byte
It can't be drawn: there is nothing to draw

"))
      (should-error (call-interactively (key-binding (kbd "RET"))) :type 'user-error)
      (tos-draw-next 2)
      (should (looking-at "Bin 2"))
      (tos-draw-previous)
      (should (looking-at "Bin 1"))
      (let ((list (current-buffer)))
        (call-interactively (key-binding (kbd "RET")))
        (should (string-prefix-p "A.DD.Z, bin 1\n" (buffer-string)))
        (switch-to-buffer list)
        (tos-draw-next)
        (forward-line)
        (tos-draw-view-here)
        (should (string-prefix-p "A.DD.Z, bin 2\n" (buffer-string)))
        (switch-to-buffer list)
        (tos-draw-write "2.png")
        (should (string-prefix-p "\211PNG" (tos-draw-tests--get "2.png")))
        (tos-draw-zoom-in)
        (should (looking-at "\\[a picture of 17×17"))
        (should (= tos-draw--scale 3))
        ;; Reverting reads the file again.
        (tos-draw-tests--put "A.DD.Z" (tos-draw-tests--document "" "\0"))
        (revert-buffer)
        (should (string-search ": 1 bin\n" (buffer-string)))
        (delete-file "A.DD.Z")
        (revert-buffer)
        (should (string-search "No such file" (buffer-string))))
      (tos-draw-file "None.HC")
      (should (string-suffix-p "\n\nIt has no sprites or other data.\n" (buffer-string)))
      ;; What is offered: the file in Dired, or that of the buffer.
      (tos-draw-tests--put "A.DD" document)
      (cl-letf (((symbol-function 'read-file-name) (lambda (_prompt _directory default &rest _) default)))
        (dolist (buffer (list (dired-noselect default-directory) (find-file-noselect "A.DD")))
          (switch-to-buffer buffer)
          (when (derived-mode-p 'dired-mode) (dired-goto-file (expand-file-name "A.DD")))
          (call-interactively #'tos-draw-file)
          (should (equal (buffer-name) "*tos-draw A.DD*")))))))

;;;; .GR files

(ert-deftest tos-draw-test-gr ()
  "A .GR file is shown as a picture when it is visited, and never written over."
  (tos-draw-tests--with `(("A.GR" . ,tos-draw-tests--gr) ("B.GR.Z" . ,(tos-draw-tests--packed tos-draw-tests--gr))
                          ("Bad.GR" . "No picture") ("c.gr" . "text\n"))
    (save-current-buffer
     (dolist (file (list (expand-file-name "A.GR") (expand-file-name "B.GR.Z")))
       (switch-to-buffer (find-file-noselect file))
       (should (derived-mode-p 'tos-draw-gr-mode))
       (should (equal (buffer-string)
                      (concat (file-name-nondirectory file) "

[a picture of 3×2 pixels; only a graphical frame can show it]

3×2 pixels, each drawn 2×2; 48 bytes

+ and - zoom, w writes a PNG file, q quits.\n")))
       (should-not (buffer-modified-p))
       (let ((bytes (tos-draw-tests--get file))
             (make-backup-files nil))
         ;; It isn't saved, whatever happens.
         (let ((inhibit-read-only t)) (goto-char (point-min)) (insert "x"))
         (should-error (save-buffer) :type 'user-error)
         (revert-buffer)
         (should (string-prefix-p (file-name-nondirectory file) (buffer-string)))
         (should-not (buffer-modified-p))
         (should-error (write-file (expand-file-name "Other.GR")) :type 'user-error)
         (should-not (file-exists-p "Other.GR"))
         (should (equal buffer-file-name file))
         (should (string-prefix-p (file-name-nondirectory file) (buffer-string)))
         (should-not (buffer-modified-p))
         (should (eq (key-binding (kbd "C-x C-w")) #'tos-draw-write))
         (revert-buffer)
         (call-interactively (key-binding "+"))
         (should (string-search "each drawn 3×3" (buffer-string)))
         (tos-draw-write "a.png")
         (should (string-prefix-p "\211PNG" (tos-draw-tests--get "a.png")))
         (delete-file "a.png")
         ;; Another mode gets what is in the file.
         (fundamental-mode)
         (should (equal (buffer-string) bytes))
         (should-not (buffer-modified-p))
         (should (equal (tos-draw-tests--get file) bytes))
         (normal-mode)
         (should (derived-mode-p 'tos-draw-gr-mode))
         (kill-buffer (get-file-buffer file)))))
    (with-current-buffer (find-file-noselect "Bad.GR")
      (should (string-search "\nIt can't be drawn: that is no .GR picture\n" (buffer-string)))
      ;; Reverting reads the file again.
      (tos-draw-tests--put "Bad.GR" tos-draw-tests--gr)
      (set-file-times "Bad.GR" (time-add nil 10))
      (should-not (verify-visited-file-modtime))
      (revert-buffer)
      (should (string-search "[a picture of 3×2 pixels" (buffer-string)))
      (should (verify-visited-file-modtime))
      (delete-file "Bad.GR")
      (revert-buffer)
      (should (string-search "No such file" (buffer-string))))
    (with-current-buffer (find-file-noselect "New.GR")
      (should (string-search "that is no .GR picture" (buffer-string)))
      (tos-draw-tests--put "New.GR" tos-draw-tests--gr)
      (revert-buffer)
      (should (string-search "[a picture of 3×2 pixels" (buffer-string))))
    (with-current-buffer (find-file-noselect "c.gr")
      (should (equal (buffer-string) "text\n"))
      (should-not (derived-mode-p 'tos-draw-mode)))
    ;; Without a file: the bytes of the buffer.
    (with-current-buffer (generate-new-buffer "X.GR")
      (set-buffer-multibyte nil)
      (insert tos-draw-tests--gr)
      (tos-draw-gr-mode)
      (should (string-search "[a picture of 3×2 pixels" (buffer-string)))
      (revert-buffer)
      (should (string-search "[a picture of 3×2 pixels" (buffer-string))))
    (tos-draw-file "A.GR")
    (should (derived-mode-p 'tos-draw-gr-mode))))

(ert-deftest tos-draw-test-gr-autoload ()
  "With its autoloads alone a .GR.Z file is shown, and other .Z files are as before."
  (tos-draw-tests--with `(("X.GR.Z" . ,(tos-draw-tests--packed tos-draw-tests--gr)))
    (make-directory "lisp")
    (copy-file tos-draw-tests--library "lisp/")
    (loaddefs-generate "lisp" (expand-file-name "lisp/loaddefs.el"))
    (with-temp-buffer
      (insert "Some text\n")
      (call-process-region (point-min) (point-max) "gzip" nil nil nil "-c")
      (let ((file (expand-file-name "Unix.Z")))
        (call-process-region (point-min) (point-max) "sh" nil nil nil "-c"
                             (format "gzip -c > %s" (shell-quote-argument file)))))
    (let ((script `(progn
                     (setq load-path (cons (expand-file-name "lisp") load-path))
                     (load (expand-file-name "lisp/loaddefs.el") nil t)
                     (setq tos-draw-program ,(tos-draw--program))
                     (princ (list (featurep 'tos-draw)
                                  (with-current-buffer (find-file-noselect "Unix.Z") (string-trim (buffer-string)))
                                  (featurep 'tos-draw)
                                  (with-current-buffer (find-file-noselect "X.GR.Z") major-mode)
                                  (featurep 'tos-draw)
                                  (progn (unload-feature 'tos-draw)
                                         (rassq 'tos-draw-file-handler file-name-handler-alist))
                                  (with-current-buffer (find-file-noselect "Unix.Z") (string-trim (buffer-string))))))))
      (with-temp-buffer
        (call-process (expand-file-name invocation-name invocation-directory) nil '(t nil) nil
                      "-Q" "--batch" "--eval" (prin1-to-string script))
        (should (equal (string-trim (buffer-string))
                       "(nil Some text nil tos-draw-gr-mode t nil Some text)"))))))

(ert-deftest tos-draw-test-handler ()
  "Only jka-compr is told to leave a .GR.Z file alone."
  (tos-draw-tests--with `(("X.GR.Z" . ,(tos-draw-tests--packed tos-draw-tests--gr)))
    (let* ((seen nil)
           (file-name-handler-alist
            (cons (cons "\\.Z\\'" (lambda (operation &rest arguments) (push operation seen)
                                    (let ((file-name-handler-alist nil)) (apply operation arguments))))
                  file-name-handler-alist)))
      (with-temp-buffer (insert-file-contents "X.GR.Z") (should (> (buffer-size) 0)))
      (should (memq 'insert-file-contents seen)))
    (let ((inhibit-file-name-handlers '(tos-draw-file-handler))
          (inhibit-file-name-operation 'insert-file-contents))
      (should (eq (find-file-name-handler "/a/X.GR.Z" 'insert-file-contents) 'jka-compr-handler)))
    (should (eq (find-file-name-handler "/a/X.GR.Z" 'insert-file-contents) 'tos-draw-file-handler))
    (should (eq (find-file-name-handler "/a/X.GR.Z" 'write-region) 'jka-compr-handler))
    (should (eq (find-file-name-handler "/a/x.gz" 'insert-file-contents) 'jka-compr-handler))))

;;;; Animation

(defmacro tos-draw-tests--at (time &rest body)
  "Do BODY when `float-time' is TIME."
  (declare (indent 1) (debug t))
  `(cl-letf (((symbol-function 'float-time) (lambda (&rest _) ,time))) ,@body))

(ert-deftest tos-draw-test-animation ()
  "Meshes spin by the clock, as long as they can be seen."
  (tos-draw-tests--with nil
    (tos-draw-tests--as-if-displayed
     (tos-draw-view tos-draw-tests--mesh)
     (pcase-let ((`((,image ,frames ,delay ,_)) tos-draw--animations)
                 (buffer (current-buffer)))
       (should (= frames 72))
       (should (timerp tos-draw--timer))
       (cl-flet ((frame-at (time) (tos-draw-tests--at time (tos-draw--tick)) (or (image-property image :index) 0)))
         (should (= (frame-at 0) 0))
         (should (= (frame-at (* 5.5 delay)) 5))
         ;; Late frames are left out, and don't end it.
         (should (= (frame-at (* 1000.5 delay)) (mod 1000 72)))
         (should (timerp tos-draw--timer))
         ;; Nobody sees it: it stands, and is looked after less often.
         (switch-to-buffer "*scratch*")
         (should (= (frame-at (* 3.5 delay)) (mod 1000 72)))
         (should (> (float-time (time-subtract (timer--time tos-draw--timer) nil)) 0.2))
         (switch-to-buffer buffer)
         (should (= (frame-at (* 3.5 delay)) 3))
         (should (< (float-time (time-subtract (timer--time tos-draw--timer) nil)) 0.1))
         ;; Zooming draws it again, and only that one spins.
         (tos-draw-zoom-in)
         (should (= (length tos-draw--animations) 1))
         (should-not (eq (caar tos-draw--animations) image))
         (setq image (caar tos-draw--animations))
         (should (= (frame-at (* 4.5 delay)) 4))
         (kill-buffer buffer)
         (tos-draw--tick)
         (should-not tos-draw--animated)
         (should-not tos-draw--timer))))))

(ert-deftest tos-draw-test-animation-places ()
  "Of many meshes only those in the window move, and one that is gone isn't missed."
  (tos-draw-tests--with `(("A.DD" . ,(apply #'tos-draw-tests--document "" (make-list 40 tos-draw-tests--mesh))))
    (tos-draw-tests--as-if-displayed
     (tos-draw-file "A.DD")
     (goto-char (point-min))
     (redisplay t)
     (let ((window (selected-window)))
       (cl-letf (((symbol-function 'window-end) (lambda (&rest _) (save-excursion (goto-char (window-start window)) (pos-bol 20)))))
         (tos-draw-tests--at 1 (tos-draw--tick))
         (let ((moved (seq-count (lambda (animation) (image-property (car animation) :index)) tos-draw--animations)))
           (should (< 3 moved 10)))))
     ;; Without a place, and with an overlay.
     (with-temp-buffer
       (switch-to-buffer (current-buffer))
       (insert "abc")
       (let* ((result (tos-draw-render-one "sprite" tos-draw-tests--mesh))
              (images (list (tos-draw-image result) (tos-draw-image result :ascent 'center)))
              (overlay (make-overlay 1 2)))
         (should (eq (image-property (cadr images) :ascent) 'center))
         (tos-draw-start-animation (car images) result)
         (tos-draw-start-animation (cadr images) result overlay)
         (tos-draw-start-animation (car images) (tos-draw-render-one "sprite" tos-draw-tests--line))
         (should (= (length tos-draw--animations) 2))
         (tos-draw-tests--at 1 (tos-draw--tick))
         (should (seq-every-p (lambda (image) (image-property image :index)) images))
         (delete-overlay overlay)
         (tos-draw-tests--at 2 (tos-draw--tick))
         (should-not (equal (image-property (car images) :index) (image-property (cadr images) :index)))
         (tos-draw-stop-animations)
         (should-not tos-draw--animations))))))

(ert-deftest tos-draw-test-toggle ()
  "Meshes stand still, and spin again."
  (tos-draw-tests--with nil
    (tos-draw-tests--as-if-displayed
     (tos-draw-view tos-draw-tests--mesh)
     (tos-draw-toggle-animations)
     (should-not tos-draw-animate)
     (should-not tos-draw--timer)
     ;; What is drawn now has one frame.
     (tos-draw-view tos-draw-tests--mesh)
     (should-not tos-draw--animations)
     (tos-draw-toggle-animations)
     (should tos-draw-animate)
     (should (= (length tos-draw--animations) 1))
     (should (timerp tos-draw--timer)))))

(provide 'tos-draw-tests)
;;; tos-draw-tests.el ends here
