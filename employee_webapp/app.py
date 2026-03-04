from flask import Flask, render_template, request, redirect, url_for, flash, jsonify
import mysql.connector
from mysql.connector import Error

app = Flask(__name__)
app.secret_key = "secret-key"

# MySQL Configuration - update password/user as needed
db_config = {
    "host": "127.0.0.1",
    "user": "root",
    "password": "sagar@2005feb",   # <<< set this (you already set it)
    "database": "company",
    "port": 3306,
    "charset": "utf8",
    "use_unicode": True
}

def get_conn():
    """
    Creates and returns a new MySQL connection.
    Raises a RuntimeError if connection fails (so caller can handle it).
    """
    try:
        conn = mysql.connector.connect(**db_config)
        if not conn.is_connected():
            raise RuntimeError("Failed to connect to the database.")
        return conn
    except Error as e:
        # Wrap mysql.connector errors
        raise RuntimeError(f"MySQL connection error: {e}")

# ---------------- Web UI routes ----------------
@app.route('/')
def home():
    return render_template('index.html')

@app.route('/add', methods=['POST'])
def add_employee():
    id = request.form.get('id', '').strip()
    name = request.form.get('name', '').strip()
    dept = request.form.get('department', '').strip()
    age_raw = request.form.get('age', '').strip()

    try:
        age = int(age_raw) if age_raw != '' else 0
    except:
        flash("Invalid age value.")
        return redirect(url_for('home'))

    if not id or not name:
        flash("ID and Name are required.")
        return redirect(url_for('home'))

    try:
        conn = get_conn()
    except RuntimeError as ex:
        flash(str(ex))
        return redirect(url_for('home'))

    cur = conn.cursor()
    try:
        sql = "REPLACE INTO employees (id, name, department, age) VALUES (%s, %s, %s, %s)"
        cur.execute(sql, (id, name, dept, age))
        conn.commit()
        flash("Employee Saved Successfully!")
    except Exception as ex:
        conn.rollback()
        flash(f"DB Error: {ex}")
    finally:
        cur.close()
        conn.close()

    return redirect(url_for('home'))

@app.route('/search', methods=['POST'])
def search_employee():
    id = request.form.get('search_id', '').strip()
    if not id:
        flash("Enter an ID to search.")
        return redirect(url_for('home'))

    try:
        conn = get_conn()
    except RuntimeError as ex:
        flash(str(ex))
        return redirect(url_for('home'))

    cur = conn.cursor()
    data = []
    try:
        cur.execute("SELECT id, name, department, age FROM employees WHERE id=%s", (id,))
        data = cur.fetchall()
    finally:
        cur.close()
        conn.close()

    return render_template('index.html', search_result=data)

@app.route('/delete', methods=['POST'])
def delete_employee():
    id = request.form.get('delete_id', '').strip()
    if not id:
        flash("Enter an ID to delete.")
        return redirect(url_for('home'))

    try:
        conn = get_conn()
    except RuntimeError as ex:
        flash(str(ex))
        return redirect(url_for('home'))

    cur = conn.cursor()
    try:
        cur.execute("DELETE FROM employees WHERE id=%s", (id,))
        conn.commit()
        flash("Employee Deleted Successfully!")
    except Exception as ex:
        conn.rollback()
        flash(f"DB Error: {ex}")
    finally:
        cur.close()
        conn.close()

    return redirect(url_for('home'))

@app.route('/prefix', methods=['POST'])
def prefix_search():
    prefix = request.form.get('prefix', '').strip()
    if prefix == '':
        flash("Enter a prefix.")
        return redirect(url_for('home'))

    try:
        conn = get_conn()
    except RuntimeError as ex:
        flash(str(ex))
        return redirect(url_for('home'))

    cur = conn.cursor()
    data = []
    try:
        cur.execute("SELECT id, name, department, age FROM employees WHERE id LIKE %s", (prefix + "%",))
        data = cur.fetchall()
    finally:
        cur.close()
        conn.close()

    return render_template('index.html', prefix_result=data)

@app.route('/all')
def view_all():
    try:
        conn = get_conn()
    except RuntimeError as ex:
        flash(str(ex))
        return redirect(url_for('home'))

    cur = conn.cursor()
    data = []
    try:
        cur.execute("SELECT id, name, department, age FROM employees")
        data = cur.fetchall()
    finally:
        cur.close()
        conn.close()

    return render_template('index.html', all_employees=data)

# ---------------- JSON API endpoints for C++ program ----------------
@app.route('/api/add', methods=['POST'])
def api_add():
    data = request.get_json(force=True, silent=True)
    if not data:
        return jsonify({"error": "invalid or missing json"}), 400

    id = str(data.get('id', '')).strip()
    name = str(data.get('name', '')).strip()
    dept = str(data.get('department', '')).strip()
    age_val = data.get('age', 0)
    try:
        age = int(age_val) if age_val is not None else 0
    except:
        age = 0

    if not id or not name:
        return jsonify({"error": "id and name required"}), 400

    try:
        conn = get_conn()
    except RuntimeError as ex:
        return jsonify({"error": str(ex)}), 500

    cur = conn.cursor()
    try:
        cur.execute("REPLACE INTO employees (id, name, department, age) VALUES (%s, %s, %s, %s)",
                    (id, name, dept, age))
        conn.commit()
    except Exception as ex:
        conn.rollback()
        return jsonify({"error": str(ex)}), 500
    finally:
        cur.close()
        conn.close()

    return jsonify({"ok": True}), 200

@app.route('/api/delete', methods=['POST'])
def api_delete():
    data = request.get_json(force=True, silent=True)
    if not data:
        return jsonify({"error": "invalid or missing json"}), 400
    id = str(data.get('id', '')).strip()
    if not id:
        return jsonify({"error": "id required"}), 400

    try:
        conn = get_conn()
    except RuntimeError as ex:
        return jsonify({"error": str(ex)}), 500

    cur = conn.cursor()
    try:
        cur.execute("DELETE FROM employees WHERE id=%s", (id,))
        conn.commit()
    except Exception as ex:
        conn.rollback()
        return jsonify({"error": str(ex)}), 500
    finally:
        cur.close()
        conn.close()

    return jsonify({"ok": True}), 200

# ---------------- Run ----------------
if __name__ == '__main__':
    # debug=True is fine for development; change host binding if you need external access
    app.run(host='0.0.0.0', port=5000, debug=True)
