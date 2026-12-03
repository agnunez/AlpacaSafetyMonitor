/**
 * jQuery plugin that turn a json object into a bootstrap form
 * use:
 *  $('#form-container').jsonFormer({
 *      title: "Just point me at a div and pass me an object",
 *      jsonObject: JSON.parse(editor.getValue());
 *  });
 *
 *  Make changes in the form and then call
 *  var newObj = $('#form-container').jsonFormer('formData');
 *
 *  Or if you just want an object representing the changes:
 *  var diff = $('#form-container').jsonFormer('getDiff');
 *
 *  I made my own decisions about which bootstrap elements to use.  You can either
 *  modify the elements after the form is rendered or you can define some of your own
 *  templates like
 *  var diff = $('#form-container').jsonFormer('options', 'stringTemplate', '<input type="text"></input>);
 *
 *  To list all options: $('#form-container').jsonFormer('options');
 * @author John Snook
 *
 * Edited by Njaal Brekke for the ESP Ascom Alpaca Library
 * Fixed getDiff error due to 'prop' being overwritten by recursion
 * Change boolean to checkbox
 */
$.widget('jsnook.jsonFormer', {
    options: {
        title: 'The data you passed',
        rootTemplate: '<div data-jf="json-object"><form class="form-horizontal json-form-inner" ></form></div>',
        objectTemplate: '<div data-jf="json-object" class="card mb-2 mt-2"><div class="card-header"><div class="jf-title"></div></div><div class="card-body"><form class="form-horizontal json-form-inner" ></form></div></div>',
        arrayTemplate: '<div data-jf="json-array" class="form-group row"><label class="control-label col-sm-4 col-form-label"></label><form class="form-inline col-sm-8 json-form-inner"></form></div>',
        stringTemplate: '<div data-jf="json-string" class="form-group row"><label for="" class="control-label col-sm-4 col-form-label"></label><div class="col-sm-8"><input type="text" class="form-control" value="" id="" placeholder="key"></div></div>',
        numberTemplate: '<div data-jf="json-number" class="form-group row"><label for="" class="control-label col-sm-4 col-form-label"></label><div class="col-sm-8"><input type="text" class="form-control" value="" id="" placeholder="key"></div></div>',
        booleanTemplate: '<div data-jf="json-boolean" class="form-group row"><label for="" class="control-label col-sm-4 col-form-label"></label><div class="col-sm-8"><div class="custom-control custom-switch"><input type="checkbox" class="custom-control-input"><label class="custom-control-label"></label></div></div></div>',
        nullTemplate: '<div data-jf="json-null" class="form-group row"><label class="control-label col-sm-4 col-form-label" for=""></label><div class="col-sm-8"><p class="form-control-plaintext">NULL</p></div></div>',
        emptyObjectTemplate: '<div data-jf="json-null" class="form-group row"><label class="control-label col-sm-4 col-form-label" for=""></label><div class="col-sm-8"><p class="form-control-plaintext">NULL</p></div></div>',
        inlineFieldTemplate: '<input type="text" class="form-control col-sm-4 " placeholder="key">'
    },
    _create: function () {
        this.jsonObject = this.options.jsonObject;
        this._makeForm();
    },
    /**
     * Private function to render the form in our element from our data.
     * @returns jQuery
     */
    _makeForm: function () {
        var self = this;
        // Element ids must be unique per form: several forms live on the same page
        var pKey = 'jf' + this.uuid;
        var container = this.element;
        container.html('');
        var box = $(this.options.rootTemplate);
        $(container).append(box);
        container = $(box).find('form');
        self._recursiveFunction('data', this.jsonObject, container, pKey, []);
        // Track edits inside THIS form only (several forms share the same key names)
        this.element.find('[data-original]').on('keyup keypress blur change', function (e) {
            let val;
            if ($(e.target).attr('type') === 'checkbox') {
                val = $(e.target).is(':checked').toString();
            } else {
                val = $(e.target).val();
            }
            if (val !== $(e.target).attr('data-original')) {
                $(e.target).attr('data-changed', true);
            } else
                $(e.target).removeAttr('data-changed');
        });
    },
    /**
     * Redraws the form
     * @returns jQuery
     */
    refresh: function () {
        this._makeForm();
    },
    /**
     * Gets the changed items from our form and pokes them into a clone of
     * the original and return it
     *
     * @returns object {jsonFormAnonym$0@call;_objectDiff}
     */
    formData: function () {
        // Deep clone, then write each changed field back through its stored key path
        // (no eval: keys come from the device and are treated as plain data).
        var newObj = JSON.parse(JSON.stringify(this.jsonObject));
        this.element.find('[data-changed="true"]').each(function () {
            var el = $(this);
            var path = el.data('path');
            if (!$.isArray(path) || path.length === 0) return;
            var val;
            if (el.attr('type') === 'checkbox') val = el.is(':checked');
            else if (el.attr('type') === 'number') { val = Number(el.val()); if (isNaN(val)) return; }
            else val = el.val();
            var obj = newObj;
            for (var i = 0; i < path.length - 1; i++) {
                if (obj === null || typeof obj !== 'object' || !(path[i] in obj)) return;
                obj = obj[path[i]];
            }
            if (obj !== null && typeof obj === 'object' && (path[path.length - 1] in obj))
                obj[path[path.length - 1]] = val;
        });
        return newObj;
    },
    getDiff: function () {
        return this._objectDiff(this.jsonObject, this.formData());
    },
    _objectDiff: function (oldObj, newObj, theDiff) {
        var self = this;
        theDiff = {};
        $.each([oldObj, newObj], function (index, obj) {
            for (var prop in obj) {
                if (obj.hasOwnProperty(prop)) {
                    if (typeof obj[prop] === "object" && obj[prop] !== null) {
                        var aDiff = self._objectDiff(oldObj[prop], newObj[prop], theDiff);
                        if ($.isEmptyObject(aDiff) === false)
                            theDiff[prop] = aDiff;
                    } else {
                        if (oldObj === undefined)
                            oldObj = {};
                        if (newObj === undefined)
                            newObj = {};
                        if (oldObj[prop] !== newObj[prop]) {
                            theDiff[prop] = newObj[prop];
                        }
                    }
                }
            }
        });
        return theDiff;
    },
    _recursiveFunction: function (key, val, container, parentKey, path) {
        $.each(val, this._eachClosure(container, parentKey, path));
    },
    _eachClosure: function (containerElem, parentKey, parentPath) {
        var ppKey = parentKey;
        var self = this;
        var container = containerElem;
        return function (key, val) {
            var pKey = ppKey + (typeof (key) === 'number' ? '[' + key + ']' : '-' + key);
            var path = parentPath.concat([key]);
            // Keys starting with '#' are read-only values shown for information
            var readOnly = typeof key === 'string' && key.charAt(0) === '#';
            // Display label only (the data path keeps the raw key): '#' dropped, '_' shown as space.
            // The text is translated by I18N's DOM observer (labels / placeholders), so it can be switched back.
            var label = String(readOnly ? key.substring(1) : key).replace(/_/g, ' ');
            var box, innerContainer;
            switch (typeof (val)) {
                case "array":
                    box = $(self.options.arrayTemplate);
                    $(box).find('label').text(label);
                    innerContainer = $(box).find('.json-form-inner');
                    $(container).append(box);
                    self._recursiveFunction(key, val, innerContainer, pKey, path);
                    break;
                case "object":
                    if (val === null) {
                        box = $(self.options.nullTemplate);
                        $(box).find('label').text(label);
                        $(box).find('p').text('N/A');
                        $(container).append(box);
                    } else if (!self._isEmpty(val)) {
                        if ($.isArray(val)) {
                            box = $(self.options.arrayTemplate);
                            $(box).find('label').text(label);
                            innerContainer = $(box).find('.json-form-inner');
                        } else {
                            box = $(self.options.objectTemplate);
                            $(box).find('.jf-title').empty().append($("<H5></H5>").text(label));
                            innerContainer = $(box).find('.json-form-inner');
                        }
                        $(container).append(box);
                        self._recursiveFunction(key, val, innerContainer, pKey, path);
                    } else {
                        box = $(self.options.emptyObjectTemplate);
                        val = JSON.stringify(val);
                        $(box).find('label').text(label);
                        $(box).find('p').attr('id', pKey)
                                .attr('value', val)
                                .attr('type', 'plain-text')
                                .attr('data-original', val)
                                .text(val);
                        $(container).append(box);
                    }
                    break;
                case "string":
                    if ($.isNumeric(key)) {
                        box = $(self.options.inlineFieldTemplate);
                    } else {
                        box = $(self.options.stringTemplate);
                        $(box).find('label').attr('for', pKey).text(label);
                        $(box).find('input')
                                .attr('id', pKey)
                                .attr('value', val)
                                .attr('data-original', val)
                                .attr('placeholder', label)
                                .prop('readonly', readOnly)
                                .data('path', path);
                    }
                    $(container).append(box);
                    break;
                case "number":
                    if ($.isNumeric(key)) {
                        box = $(self.options.inlineFieldTemplate);
                        $(box).attr('type', 'number')
                                .attr('id', pKey)
                                .attr('data-original', val)
                                .attr('value', val);
                    } else {
                        box = $(self.options.stringTemplate);
                        $(box).find('label').attr('for', pKey).text(label);
                        $(box).find('input')
                                .attr('id', pKey)
                                .attr('value', val)
                                .attr('placeholder', label)
                                .attr('data-original', val)
                                .attr('type', 'number')
                                .attr('step','any')
                                .prop('readonly', readOnly)
                                .data('path', path);
                    }
                    $(container).append(box);
                    break;
                case "boolean":
                    box = $(self.options.booleanTemplate);
                    $(box).find('label').first().text(label);
                    $(box).find('label').last().attr('for', pKey);
                    $(box).find('input')
                        .attr('id', pKey)
                        .attr('data-original', val)
                        .prop('checked', val)
                        .prop('disabled', readOnly)
                        .data('path', path);
                    $(container).append(box);
                    break;
                case "null":
                    box = $(self.options.nullTemplate);
                    $(box).find('label').text(label);
                    $(box).find('p').attr('id', pKey)
                            .attr('value', JSON.stringify(val))
                            .attr('type', 'plain-text')
                            .text(JSON.stringify(val));
                    $(container).append(box);
                    break;
            }
        }
    },
    _isEmpty: function (obj) {
        for (var key in obj) {
            if (obj.hasOwnProperty(key))
                return false;
        }
        return true;
    }

});
